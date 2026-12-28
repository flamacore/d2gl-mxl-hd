// rt.hlsl: ray-traced shadows, ambient occlusion, bounced light and reflections for D2GL HD-2D (see d2rt.cpp).
//
// The scene is the game's own fake 3D (lighting.glsl): every pixel of the height buffer is a point at
// worldPos(flat layout position, height); standing sprites come out as vertical cards, floors as the ground. `grid`
// turns that into triangles (cut where neighbours don't touch), `trace` casts DXR inline rays against them and blends
// with the history along the world scroll, `resolve` smooths and writes what the game reads back.
// Images are upright (row 0 = top); game positions are game px with y up, as in lighting.glsl.
//
// MIT licence (see LICENSE in this folder).

#define LIGHTS 48
struct Trace { // = D2RTTrace (d2rt_shared.h); structured buffers pack like C
	float2 game;
	float4 persp, perspk;
	float2 shift;
	float darkness, intensity;
	int lights, shadowed;
	float light_size, reach2;
	uint effects;
	float ao_radius, gi_reach, refl_length, gloss;
	int ao_rays, gi_rays, shadow_rays;
	float temporal, detail;
	float4 light_pos[LIGHTS];
	float4 light_color[LIGHTS];
	float light_height[LIGHTS];
};
struct Consts { // = RTConsts (d2rt.cpp)
	float2 fx;   // effects size (px)
	uint2 cells; // grid cells
	uint frame, reset, pad0, pad1;
	Trace rt;
};

RaytracingAccelerationStructure Scene : register(t0);
Texture2D<float2> Height : register(t1);
Texture2D<float4> Albedo : register(t2);
Texture2D<float4> SceneImg : register(t3);
Texture2D<float4> Emit : register(t4);
Texture2D<float4> Hist0 : register(t5); // shadows 0..3
Texture2D<float4> Hist1 : register(t6); // shadows 4..7
Texture2D<float4> Hist2 : register(t7); // shadows 8..11
Texture2D<float4> Hist3 : register(t8); // rgb bounced light, a AO
Texture2D<float4> Hist4 : register(t9); // rgb reflection, a hit
Texture2D<float4> Hist5 : register(t10); // height, kind
ByteAddressBuffer VertsR : register(t11);
StructuredBuffer<Consts> K : register(t12);

RWByteAddressBuffer Verts : register(u0);
RWTexture2D<float4> Cur0 : register(u1);
RWTexture2D<float4> Cur1 : register(u2);
RWTexture2D<float4> Cur2 : register(u3);
RWTexture2D<float4> Cur3 : register(u4);
RWTexture2D<float4> Cur4 : register(u5);
RWTexture2D<float4> Cur5 : register(u6);
RWTexture2D<unorm float4> OutSh0 : register(u7);
RWTexture2D<unorm float4> OutSh1 : register(u8);
RWTexture2D<unorm float4> OutSh2 : register(u9);
RWTexture2D<float4> OutGI : register(u10);
RWTexture2D<float4> OutRefl : register(u11);

SamplerState Lin : register(s0);

// Always read in place: a local copy of the struct drags the whole light table along (12x the trace time).
#define RT K[0].rt

// ---------------------------------------------------------------- the game's fake 3D (lighting.glsl)
float3 worldPos(float2 s, float h) { return float3(s.x, h, 2.0 * (s.y - h)); }

float2 orthoToPersp(float2 s, float h)
{
	if (RT.persp.x <= 0.0)
		return s;
	float Y = RT.persp.w - s.y;
	float f = RT.persp.x / max(RT.persp.x - RT.perspk.x * h - RT.perspk.y * Y, 0.2 * RT.persp.x);
	float2 q = float2(RT.persp.y + (s.x - RT.persp.y) * f, RT.persp.w - (Y * f - RT.persp.z));
	float2 C = float2(RT.persp.y, RT.persp.w * 0.5);
	return C + (q - C) * RT.perspk.z + float2(RT.perspk.w, 0.0);
}

float2 perspToOrtho(float2 s, float h)
{
	if (RT.persp.x <= 0.0)
		return s;
	float2 C = float2(RT.persp.y, RT.persp.w * 0.5);
	s = C + (s - float2(RT.perspk.w, 0.0) - C) / RT.perspk.z;
	float D = RT.persp.x;
	float A = RT.persp.w - s.y + RT.persp.z;
	float Y = A * (D - RT.perspk.x * h) / (D + RT.perspk.y * A);
	float f = D / (D - RT.perspk.x * h - RT.perspk.y * Y);
	return float2(RT.persp.y + (s.x - RT.persp.y) / f, RT.persp.w - Y);
}

float2 pixToGame(float2 pix) { return float2(pix.x / K[0].fx.x, 1.0 - pix.y / K[0].fx.y) * K[0].rt.game; } // pixel centre -> screen (y up)
float2 gameToUV(float2 sp) { return float2(sp.x, K[0].rt.game.y - sp.y) / K[0].rt.game; }                  // screen (y up) -> upright uv

int kindOf(float k) { return k < -0.5 ? 0 : int(k + 0.5); } // water (-1) is floor

float3 pointAt(uint2 px, out int kind)
{
	float2 hk = Height.Load(int3(px, 0));
	kind = kindOf(hk.y);
	return worldPos(perspToOrtho(pixToGame(float2(px) + 0.5), hk.x), hk.x);
}

// Normals as lighting.glsl: floor up, cards face the camera, walls face out along their base.
float3 normalOf(int kind)
{
	if (kind == 1) return float3(0.0, 0.4472, -0.8944);
	if (kind == 2) return float3(0.7071, 0.0, -0.7071);
	if (kind == 3) return float3(-0.7071, 0.0, -0.7071);
	return float3(0.0, 1.0, 0.0);
}

// ---------------------------------------------------------------- grid: height buffer -> triangles
// Two triangles per cell of `detail` px. A triangle whose corners are far apart in 3D (a card's top edge against the
// floor behind it, its side against the floor beside it) is not a surface: NaN positions make DXR skip it.
[numthreads(8, 8, 1)]
void grid(uint3 id : SV_DispatchThreadID)
{
	const uint2 cells = K[0].cells;
	if (id.x >= cells.x || id.y >= cells.y)
		return;
	const uint c = (uint)RT.detail;
	const uint2 last = uint2(K[0].fx) - 1;
	int kd;
	float3 p00 = pointAt(min(id.xy * c, last), kd);
	float3 p10 = pointAt(min((id.xy + uint2(1, 0)) * c, last), kd);
	float3 p01 = pointAt(min((id.xy + uint2(0, 1)) * c, last), kd);
	float3 p11 = pointAt(min((id.xy + uint2(1, 1)) * c, last), kd);
	const float lim = 6.0 * c * RT.game.x / K[0].fx.x; // game px: a cell's diagonal (z runs twice as fast) with margin
	float3 tri[6] = { p00, p10, p11, p00, p11, p01 };
	const uint base = (id.y * cells.x + id.x) * 72;
	[unroll] for (int t = 0; t < 2; t++) {
		float3 a = tri[t * 3], b = tri[t * 3 + 1], e = tri[t * 3 + 2];
		bool ok = max(max(distance(a, b), distance(b, e)), distance(e, a)) < lim;
		[unroll] for (int v = 0; v < 3; v++)
			Verts.Store3(base + (t * 3 + v) * 12, ok ? asuint(tri[t * 3 + v]) : uint3(0x7FC00000, 0x7FC00000, 0x7FC00000));
	}
}

// ---------------------------------------------------------------- trace
uint hash(uint x)
{
	x ^= x >> 16; x *= 0x7feb352du;
	x ^= x >> 15; x *= 0x846ca68bu;
	x ^= x >> 16;
	return x;
}
float rnd(inout uint s) { s = hash(s); return float(s & 0xFFFFFFu) / 16777216.0; }

float3 cosineDir(float3 N, inout uint s)
{
	float u = rnd(s), v = rnd(s);
	float r = sqrt(u), a = 6.2831853 * v;
	float3 T = normalize(abs(N.y) < 0.9 ? cross(N, float3(0, 1, 0)) : cross(N, float3(1, 0, 0)));
	float3 B = cross(N, T);
	return normalize(T * (r * cos(a)) + B * (r * sin(a)) + N * sqrt(max(1.0 - u, 0.0)));
}

float3 inSphere(inout uint s)
{
	float3 d = float3(rnd(s), rnd(s), rnd(s)) * 2.0 - 1.0;
	return d * (pow(rnd(s), 0.3333) / max(length(d), 1e-3));
}

bool blocked(float3 O, float3 D, float tmin, float tmax)
{
	RayQuery<RAY_FLAG_ACCEPT_FIRST_HIT_AND_END_SEARCH | RAY_FLAG_FORCE_OPAQUE | RAY_FLAG_SKIP_PROCEDURAL_PRIMITIVES> q;
	RayDesc r = { O, tmin, D, tmax };
	q.TraceRayInline(Scene, 0, 0xFF, r);
	q.Proceed();
	return q.CommittedStatus() == COMMITTED_TRIANGLE_HIT;
}

// Nearest hit: distance (or -1) and the hit triangle's normal, facing the ray.
float closest(float3 O, float3 D, float tmin, float tmax, out float3 Nh)
{
	RayQuery<RAY_FLAG_FORCE_OPAQUE | RAY_FLAG_SKIP_PROCEDURAL_PRIMITIVES> q;
	RayDesc r = { O, tmin, D, tmax };
	q.TraceRayInline(Scene, 0, 0xFF, r);
	while (q.Proceed()) {}
	Nh = float3(0, 1, 0);
	if (q.CommittedStatus() != COMMITTED_TRIANGLE_HIT)
		return -1.0;
	const uint o = q.CommittedPrimitiveIndex() * 36;
	float3 a = asfloat(VertsR.Load3(o)), b = asfloat(VertsR.Load3(o + 12)), c = asfloat(VertsR.Load3(o + 24));
	Nh = normalize(cross(b - a, c - a));
	if (dot(Nh, D) > 0.0)
		Nh = -Nh;
	return q.CommittedRayT();
}

// Light leaving a surface point: the game's own image there (darkened as the lighting pass does), the dynamic lights
// (unshadowed, lighting.glsl's falloff) on its colour, and its glow. Read where the point shows on screen.
float3 radiance(float3 H, float3 Nh)
{
	float2 uv = gameToUV(orthoToPersp(float2(H.x, H.y + H.z * 0.5), H.y));
	if (any(uv < 0.0) || any(uv > 1.0))
		return 0.0;
	int3 px = int3(uv * K[0].fx, 0);
	float3 sc = SceneImg.Load(px).rgb, al = Albedo.Load(px).rgb, em = Emit.Load(px).rgb;
	float d = RT.darkness;
	float3 base = pow(sc, 1.0 + d * 0.8) * (1.0 - min(d * 0.4, 0.85));
	float3 L = 0.0;
	for (int i = 0; i < RT.lights; i++) {
		float3 V = worldPos(RT.light_pos[i].xy, RT.light_height[i]) - H;
		float x = (V.x * V.x + 0.64 * V.z * V.z + 0.1 * V.y * V.y) / (RT.light_pos[i].z * RT.light_pos[i].z);
		if (x < 1.0) {
			float a = 1.0 - x;
			L += RT.light_color[i].rgb * (RT.light_pos[i].w * a * a / (1.0 + 6.0 * x)) * saturate(0.3 + 0.7 * dot(Nh, normalize(V)));
		}
	}
	float m = max(L.r, max(L.g, L.b));
	L = L / (m + 1e-4) * (m * 2.0 / (m + 1.0));
	return base + al * L * (RT.intensity * 0.6) + em;
}

[numthreads(8, 8, 1)]
void trace(uint3 id : SV_DispatchThreadID)
{
	if (any(id.xy >= uint2(K[0].fx)))
		return;
	float2 hk = Height.Load(int3(id.xy, 0));
	const int kind = kindOf(hk.y);
	const float tag = Emit.Load(int3(id.xy, 0)).a;
	const float2 pp = pixToGame(float2(id.xy) + 0.5);
	const float3 P = worldPos(perspToOrtho(pp, hk.x), hk.x);
	const float3 N = normalOf(kind);
	const float3 O = P + N * 0.5;
	const float tmin = kind == 0 ? 0.25 : 4.0; // sprites: skip their own card
	uint s = hash(id.x * 1973u + id.y * 9277u + K[0].frame * 26699u) | 1u;

	float occ[12];
	[loop] for (int i = 0; i < 12; i++) { // not unrolled: one ray query in the shader instead of 12
		occ[i] = 0.0;
		if ((RT.effects & 1u) && i < RT.shadowed) {
			float3 L3 = worldPos(RT.light_pos[i].xy, RT.light_height[i]);
			float3 V = L3 - P;
			if ((V.x * V.x + 0.64 * V.z * V.z + 0.1 * V.y * V.y) / (RT.light_pos[i].z * RT.light_pos[i].z) < RT.reach2) {
				for (int r = 0; r < RT.shadow_rays; r++) {
					float3 D = L3 + inSphere(s) * RT.light_size - O;
					float len = length(D);
					occ[i] += blocked(O, D / len, tmin, len - 1.0) ? 1.0 : 0.0;
				}
				occ[i] /= float(RT.shadow_rays);
			}
		}
	}

	float ao = 0.0;
	if (RT.effects & 2u) {
		for (int r = 0; r < RT.ao_rays; r++) {
			float3 Nh;
			float d = closest(O, cosineDir(N, s), tmin, RT.ao_radius, Nh);
			ao += d >= 0.0 ? 1.0 - d / RT.ao_radius : 0.0;
		}
		ao /= float(RT.ao_rays);
	}

	float3 gi = 0.0;
	if (RT.effects & 4u) {
		for (int r = 0; r < RT.gi_rays; r++) {
			float3 D = cosineDir(N, s), Nh;
			float d = closest(O, D, tmin, RT.gi_reach, Nh);
			if (d >= 0.0)
				gi += radiance(O + D * d, Nh);
		}
		gi /= float(RT.gi_rays);
	}

	float4 refl = 0.0;
	if ((RT.effects & 8u) && kind == 0 && tag > 0.75) { // floors: the view ray (along -C) mirrored about the ground
		float3 D = normalize(float3(0.0, 1.0, 2.0) + inSphere(s) * RT.gloss), Nh;
		float d = closest(O, D, 0.25, RT.refl_length, Nh);
		if (d >= 0.0)
			refl = float4(radiance(O + D * d, Nh), 1.0 - d / RT.refl_length);
	}

	// History: where this surface was last trace (moved with the world scroll), if it's the same surface.
	float w = 1.0;
	float2 puv = gameToUV(orthoToPersp(perspToOrtho(pp, hk.x) - RT.shift, hk.x));
	if (!K[0].reset && all(puv > 0.0) && all(puv < 1.0)) {
		float2 ph = Hist5.Load(int3(puv * K[0].fx, 0)).xy;
		if (abs(ph.x - hk.x) < 3.0 + 0.05 * hk.x && abs(ph.y - hk.y) < 0.5)
			w = RT.temporal;
	}
	float4 h0 = 0, h1 = 0, h2 = 0, h3 = 0, h4 = 0;
	if (w < 1.0) {
		h0 = Hist0.SampleLevel(Lin, puv, 0); h1 = Hist1.SampleLevel(Lin, puv, 0); h2 = Hist2.SampleLevel(Lin, puv, 0);
		h3 = Hist3.SampleLevel(Lin, puv, 0); h4 = Hist4.SampleLevel(Lin, puv, 0);
	}
	Cur0[id.xy] = lerp(h0, float4(occ[0], occ[1], occ[2], occ[3]), w);
	Cur1[id.xy] = lerp(h1, float4(occ[4], occ[5], occ[6], occ[7]), w);
	Cur2[id.xy] = lerp(h2, float4(occ[8], occ[9], occ[10], occ[11]), w);
	Cur3[id.xy] = lerp(h3, float4(gi, ao), w);
	Cur4[id.xy] = lerp(h4, refl, w);
	Cur5[id.xy] = float4(hk, 0.0, 0.0);
}

// ---------------------------------------------------------------- resolve: edge-aware blur -> what the game reads
[numthreads(8, 8, 1)]
void resolve(uint3 id : SV_DispatchThreadID)
{
	if (any(id.xy >= uint2(K[0].fx)))
		return;
	const int2 last = int2(K[0].fx) - 1;
	float2 c = Cur5[id.xy].xy;
	float4 s0 = 0, s1 = 0, s2 = 0, gi = 0, rf = 0;
	float ws = 0.0, wg = 0.0;
	for (int y = -2; y <= 2; y++)
		for (int x = -2; x <= 2; x++) {
			int2 q = clamp(int2(id.xy) + int2(x, y), 0, last);
			float2 h = Cur5[q].xy;
			float same = (abs(h.y - c.y) < 0.5 ? 1.0 : 0.0) * exp(-abs(h.x - c.x) * 0.5);
			float w = same * exp(-0.35 * float(x * x + y * y));
			gi += Cur3[q] * w, rf += Cur4[q] * w, wg += w;
			if (abs(x) <= 1 && abs(y) <= 1) {
				s0 += Cur0[q] * w, s1 += Cur1[q] * w, s2 += Cur2[q] * w, ws += w;
			}
		}
	OutSh0[id.xy] = saturate(s0 / ws);
	OutSh1[id.xy] = saturate(s1 / ws);
	OutSh2[id.xy] = saturate(s2 / ws);
	OutGI[id.xy] = gi / wg;
	OutRefl[id.xy] = rf / wg;
}
