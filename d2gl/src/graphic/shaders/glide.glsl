/*
	D2GL: Diablo 2 LoD Glide/DDraw to OpenGL Wrapper.
	Copyright (C) 2023  Bayaraa

	This program is free software: you can redistribute it and/or modify
	it under the terms of the GNU General Public License as published by
	the Free Software Foundation, either version 3 of the License, or
	(at your option) any later version.

	This program is distributed in the hope that it will be useful,
	but WITHOUT ANY WARRANTY; without even the implied warranty of
	MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
	GNU General Public License for more details.

	You should have received a copy of the GNU General Public License
	along with this program.  If not, see <https://www.gnu.org/licenses/>.
*/

#ifdef VERTEX

layout(location = 0) in vec2 Position;
layout(location = 1) in vec2 TexCoord;
layout(location = 2) in vec4 Color1;
layout(location = 3) in vec4 Color2;
layout(location = 4) in ivec2 TexIds;
layout(location = 5) in uvec4 Flags;
layout(location = 6) in vec4 Interp; // animation interpolation: slot + 1, t * 10000, previous-frame texel xy
layout(location = 7) in vec2 Ground; // 3D lighting: ground line below the vertex (game px, y down), kind
layout(location = 8) in vec2 Motion; // TAA: unit screen motion (1/16 game px), 0: static world

uniform mat4 u_MVP;
uniform vec4 u_Shadow; // x > 0: shadow pass (coverage per sample), yz: light ground point (game px), w: light height
uniform vec4 u_ShadowOwner; // xy: foot point of the sprite the light belongs to (casts no shadow from it), z: max length
uniform vec2 u_Jitter;      // TAA: sub-pixel offset of the world this frame (NDC)
uniform vec4 u_Persp;       // perspective: x camera distance D (game px, 0 off), y screen center x, z upward shift (game px), w game height
uniform vec4 u_PerspK;      // x height nearness kh, y depth nearness ky (tilt), z zoom

out vec2 v_TexCoord;
out vec4 v_Color1;
out vec4 v_Color2;
flat out ivec2 v_TexIds;
flat out uvec4 v_Flags;
flat out vec2 v_InterpA; // x: history slot + 1 (0: off), y: blend progress toward the current frame
out vec2 v_InterpP;      // texel in the previous frame
out vec3 v_Ground;       // x: ground line, y: kind, z: vertex y (game px, y down)
out vec2 v_Flat;         // flat vertex position (game px, y down)
flat out vec2 v_Motion;

void main()
{
	gl_Position = u_MVP * vec4(Position, 0.0, 1.0);
	if (u_Shadow.x > 0.0) {
		// The sprite stands upright on its foot point (packed into Color2 by the CPU). Each corner sits at
		// ground point g with height z; the ray from the light through it hits the ground at
		// g + (g - light) * z / (h - z). Written homogeneous so the sprite maps projectively (perspective-
		// correct texture).
		vec4 b = floor(Color2 * 255.0 + 0.5);
		vec2 foot = vec2(b.x + b.y * 256.0, b.z + b.w * 256.0) - 16384.0;
		float z = foot.y - Position.y;
		vec2 g = vec2(Position.x, foot.y);
		// Physical length is distance * z / (h - z): huge for D2's low lights. w is raised so the shadow
		// reaches at most u_ShadowOwner.z caster heights from its foot, keeping the projective form.
		float w = max(u_Shadow.w - z, length(g - u_Shadow.yz) / u_ShadowOwner.z + 1.0);
		gl_Position = u_MVP * vec4(g * (w + z) - u_Shadow.yz * z, 0.0, w);
		if (all(lessThan(abs(foot - u_ShadowOwner.xy), vec2(1.5))))
			gl_Position = vec4(2.0, 2.0, 2.0, 1.0); // outside the clip volume
		// Walls (foot on their base line) cast only away from lights clearly in front of them (screen-down side):
		// a light against or behind a wall would flip its shadow onto the open ground in front.
		if (Flags.w >= 22u && dot(u_Shadow.yz - g, normalize(Flags.w == 22u ? vec2(0.5, 1.0) : vec2(-0.5, 1.0))) < 6.0)
			gl_Position = vec4(2.0, 2.0, 2.0, 1.0);

	}
	v_TexCoord = TexCoord;
	v_Color1 = Color1.bgra;
	v_Color2 = Color2.abgr;
	v_TexIds = TexIds;
	v_Flags = Flags;
	v_InterpA = vec2(Interp.x, Interp.y / 10000.0);
	v_InterpP = Interp.zw;
	v_Ground = vec3(Ground, Position.y);
	v_Flat = Position;
	v_Motion = Motion / 16.0;
	// Perspective: world vertices (class set) move to where a perspective camera sees them. Each vertex knows its 3D
	// position: floors height 0, cards and walls stand on their ground line, roofs carry their height. The scale is 1
	// at the top edge's ground and grows toward the camera (c: nearness, 0 there), so the view never needs anything
	// beyond what the game draws; the image is shifted up so the player stays centred. Homogeneous w keeps textures
	// perspective-correct. The lighting pass maps pixels back (perspToOrtho).
	if (u_Persp.x > 0.0 && ((TexIds.y >> 8) & 7) != 0 && u_Shadow.x <= 0.0) {
		float h = Ground.y > 0.5 && Ground.y < 5.5 ? max(Ground.x - Position.y, 0.0) : 0.0; // 6: water, a floor
		float c = u_PerspK.x * h + u_PerspK.y * Position.y;
		float wq = max((u_Persp.x - c) / u_Persp.x, 0.2);
		vec2 s = vec2(u_Persp.y + (Position.x - u_Persp.y) / wq, Position.y / wq - u_Persp.z);
		vec2 C = vec2(u_Persp.y, u_Persp.w * 0.5);
		s = C + (s - C) * u_PerspK.z + vec2(u_PerspK.w, 0.0); // w: camera lag
		vec4 cp = u_MVP * vec4(s, 0.0, 1.0);
		gl_Position = vec4(cp.xyz * wq, wq);
	}
	gl_Position.xy += u_Jitter * gl_Position.w;
}

// =============================================================
#elif FRAGMENT

layout(location = 0) out vec4 FragColor;
layout(location = 1) out vec4 FragColorMap;
layout(location = 2) out vec4 FragColorMask;
layout(location = 3) out vec4 FragColorHD;
layout(location = 4) out vec4 FragColorAlbedo; // unlit surface color (lighting pass input)
layout(location = 5) out vec4 FragColorEmit;   // additive draws = light emitters
layout(location = 6) out vec4 FragHeight;      // 3D lighting: x: height above the ground (game px), y: kind
layout(location = 7) out vec4 FragMotion;      // TAA: xy unit screen motion (game px), 0: static world

layout(std140) uniform ubo_Colors {
	vec4 u_Palette[256];
	vec4 u_Gamma[256];
};

uniform sampler2DArray u_Texture;
uniform vec4 u_Shadow;
uniform vec4 u_SpriteFilter; // x: strength (0 = off), y: 1 / (2 * sigma^2), z: additive effect brightness

in vec2 v_TexCoord;
in vec4 v_Color1;
in vec4 v_Color2;
flat in ivec2 v_TexIds;
flat in uvec4 v_Flags;
flat in vec2 v_InterpA;
in vec2 v_InterpP;
in vec3 v_Ground;
in vec2 v_Flat;
uniform vec4 u_Player; // xy: player foot (flat game px, y down), z: 1 = known
flat in vec2 v_Motion;

// v_TexIds.y: bits 0-3 log2(width), 4-7 log2(height), 8-10 class (0 ui, 1 sprite, 2 ground, 3 wall, 4 shadow),
// 11-12 blend index (0 opaque, 1 multiply, 2 additive, 3 alpha), 13 wall D2 wanted faded (perspective).
// ponytail: per-class strengths hardcoded, expose in ini if tuning per class matters.
const int INTERP_FIRST_LAYER = 512; // AnimInterp::FIRST_LAYER
const int INTERP_FLOW_LAYER = 576;  // AnimInterp::FLOW_LAYER
vec2 g_CurOffset = vec2(0.0);       // warp of the current frame's texel lookups (animation interpolation)
float g_EdgeAlpha = 1.0;            // coverage of soft sprite edges (blend 0 alpha-blends)
int g_Class = 0;                    // draw class (see v_TexIds.y)

// Motion of the previous frame at texel q (8x8 cells, bilinear between cell centres), in texels.
vec2 interpFlow(int slot, vec2 q)
{
	ivec2 base = ivec2((slot % 8) * 64, ((slot / 8) % 16) * 32);
	int layer = INTERP_FLOW_LAYER + slot / 128;
	vec2 c = q / 8.0 - 0.5;
	ivec2 c0 = ivec2(floor(c));
	vec2 f = c - vec2(c0);
	vec2 m[4];
	for (int i = 0; i < 4; i++) {
		ivec2 cell = clamp(c0 + ivec2(i & 1, i >> 1), ivec2(0), ivec2(31));
		float dx = texelFetch(u_Texture, ivec3(base + ivec2(cell.x * 2, cell.y), layer), 0).r * 255.0;
		float dy = texelFetch(u_Texture, ivec3(base + ivec2(cell.x * 2 + 1, cell.y), layer), 0).r * 255.0;
		m[i] = (vec2(dx, dy) - 128.0) / 4.0;
	}
	return mix(mix(m[0], m[1], f.x), mix(m[2], m[3], f.x), f.y);
}
const float EFFECT_SPRITE = 0.65; // inherent dimming of additive effect sprites, on top of the slider
const float CLASS_STRENGTH[5] = float[](0.0, 0.5, 1.0, 0.75, 0.0);

// Outside the cell the texture is mirrored: D2 cuts walls into 32 px blocks and big sprites into chunks, and
// repeating the edge texel instead smoothed the edge columns differently, showing every join as a line.
vec4 texel(float r, bool ckey) // premultiplied; alpha 0 or 1
{
	int idx = int(r * 255.0 + 0.5);
	return ckey && idx == 0 ? vec4(0.0) : vec4(u_Palette[idx].rgb, 1.0);
}

vec4 fetchTexel(ivec2 p, ivec2 lo, ivec2 hi, bool ckey)
{
	p = max(p, 2 * lo - 1 - p); // p < lo: reflected inside (GLSL 3.3 has no integer mix)
	p = min(p, 2 * hi + 1 - p);
	return texel(texelFetch(u_Texture, ivec3(clamp(p, lo, hi), v_TexIds.x), 0).r, ckey);
}

// Per-sprite xBR-lv2 (Hyllian's xBR level 2, CORNER_C, freescale) inside the sprite's own atlas cell,
// then a 4x4 bilateral that averages low-contrast grit and keeps real edges.
// Transparent texels get a luma far from any color, so silhouettes are reconstructed too;
// colors are premultiplied so edges never pick up the key color.
const vec3 XBR_Y = vec3(0.2126, 0.7152, 0.0722) * 48.0;
const float XBR_EQ = 15.0;
const float XBR_LV2 = 2.0;

vec4 T[25]; // premultiplied texels, (y + 2) * 5 + (x + 2) relative to the texel under the fragment

vec4 tx(int x, int y) { return T[(y + 2) * 5 + (x + 2)]; }
// The 3x3 middle by offsets only known per pixel. T itself is never indexed that way: it would move from registers to
// memory, which is slow.
vec4 pick(ivec2 o)
{
	return o.y < 0 ? (o.x < 0 ? tx(-1, -1) : o.x > 0 ? tx(1, -1) : tx(0, -1))
		: o.y > 0 ? (o.x < 0 ? tx(-1, 1) : o.x > 0 ? tx(1, 1) : tx(0, 1))
		: (o.x < 0 ? tx(-1, 0) : o.x > 0 ? tx(1, 0) : tx(0, 0));
}
float lum(vec4 c) { return c.a > 0.0 ? dot(c.rgb, XBR_Y) : -48.0; }
vec4 lum4(vec4 a, vec4 b, vec4 c, vec4 d) { return vec4(lum(a), lum(b), lum(c), lum(d)); }
vec4 df(vec4 a, vec4 b) { return abs(a - b); }
vec4 eqv(vec4 a, vec4 b) { return vec4(lessThan(df(a, b), vec4(XBR_EQ))); }
vec4 nev(vec4 a, vec4 b) { return vec4(notEqual(a, b)); }
vec4 wdist(vec4 a, vec4 b, vec4 c, vec4 d, vec4 e, vec4 f, vec4 g, vec4 h) { return df(a, b) + df(a, c) + df(d, e) + df(d, f) + 4.0 * df(g, h); }
float cdf(vec4 a, vec4 b) { vec4 d = abs(a - b); return d.r + d.g + d.b + d.a; }

// Steering kernel regression (Takeda, Farsiu & Milanfar 2007) on the 5x5 texels in T: the local structure
// tensor gives the edge direction and how straight it is; a Gaussian stretched along the edge and narrow across
// it averages grit away without crossing edges, and its subtexel placement draws straight lines as straight
// anti-aliased lines at the render scale. A second, robust pass weighs colors against the first estimate.
vec3 steerSample(vec2 tpf, ivec2 tp, float amount, bool ckey, bool soft, out float coverage)
{
	vec2 fp = tpf - vec2(tp) + 2.0;      // sample point in T's frame (texel k centre at (k % 5, k / 5) + 0.5)
	float dl = clamp(max(fwidth(tpf.x), fwidth(tpf.y)), 0.05, 1.0);
	if (ckey && !soft && g_Class != 3 && T[12].a <= 0.0) { // hard-edged and see-through here: nothing to filter
		coverage = 0.0;
		return vec3(0.0);
	}
	float v[25];
	for (int k = 0; k < 25; k++)
		v[k] = dot(T[k].rgb, vec3(0.2126, 0.7152, 0.0722)) + 0.6 * T[k].a; // premultiplied luma + silhouette
	float jxx = 0.0, jxy = 0.0, jyy = 0.0;
	for (int y = 1; y <= 3; y++)
		for (int x = 1; x <= 3; x++) {
			int k = y * 5 + x;
			vec2 g = 0.5 * vec2(v[k + 1] - v[k - 1], v[k + 5] - v[k - 5]);
			vec2 d = vec2(x, y) + 0.5 - fp;
			float w = exp(-0.5 * dot(d, d));
			jxx += w * g.x * g.x; jxy += w * g.x * g.y; jyy += w * g.y * g.y;
		}
	float tr = jxx + jyy;
	float R = sqrt((jxx - jyy) * (jxx - jyy) + 4.0 * jxy * jxy);
	float coh = R / (tr + 1e-4); // 0 flat or corner, 1 straight edge
	vec2 dbl = vec2(jxx - jyy, 2.0 * jxy) / max(R, 1e-9); // cos, sin of twice the angle across the edge
	float base = mix(0.5, 1.0, amount);
	float sc = max(mix(base, 0.42, coh), 0.45 * dl); // across the edge: stays crisp
	float sa = mix(base, 1.0 + 1.4 * amount, coh);    // along it: long when the edge is straight
	vec2 inv = 0.5 / vec2(sc * sc, sa * sa);
	// the stretched Gaussian's exponent as a quadratic form in the texel offset: xx, xy, yy
	vec3 form = vec3(inv.x + inv.y + (inv.x - inv.y) * vec3(dbl.x, 0.0, -dbl.x)) * 0.5;
	form.y = (inv.x - inv.y) * dbl.y;

	float ws[25];
	vec4 s1 = vec4(0.0);
	float wsum = 0.0;
	for (int k = 0; k < 25; k++) {
		vec2 d = vec2(k % 5, k / 5) + 0.5 - fp;
		ws[k] = exp(-dot(form, vec3(d.x * d.x, d.x * d.y, d.y * d.y)));
		s1 += ws[k] * T[k];
		wsum += ws[k];
	}
	float alpha = s1.a / wsum;
	// Floors keep their exact texel outline (diamonds interlock everywhere). Walls cut hard at the straightened 0.5
	// contour: a neighbouring tile's complementary stair straightens to the same line, so joins stay sealed, and
	// TAA anti-aliases the line. Soft (blended) edges would let the background leak through joins.
	coverage = !ckey ? 1.0 : soft ? clamp((alpha - 0.5) / max(fwidth(alpha), 1e-3) + 0.5, 0.0, 1.0) : g_Class == 3 ? step(0.5, alpha) : T[12].a;
	if (s1.a <= 1e-5)
		return vec3(0.0);
	vec3 ref = s1.rgb / s1.a;

	vec3 sum = vec3(0.0);
	float w2 = 0.0;
	for (int k = 0; k < 25; k++) {
		vec3 dr = T[k].rgb - ref; // texel alpha is 0 or 1
		float w = ws[k] * T[k].a * exp(-dot(dr, dr) * u_SpriteFilter.y);
		sum += w * T[k].rgb;
		w2 += w;
	}
	return w2 > 1e-6 ? sum / w2 : ref;
}

// soft: anti-aliased silhouette (sprites): coverage also takes the distance to the 0.5 contour of the bilinear
// alpha field, one output pixel wide, so outlines blend instead of stair-stepping. Not for tiles (seams).
vec3 spriteSample(float amount, bool ckey, bool soft, out float coverage)
{
	ivec2 dim = ivec2(1 << (v_TexIds.y & 15), 1 << ((v_TexIds.y >> 4) & 15));
	vec2 tpf = v_TexCoord * 512.0 + g_CurOffset;
	ivec2 tp = ivec2(floor(tpf));
	ivec2 lo = (ivec2(floor(v_TexCoord * 512.0)) / max(dim.x, dim.y)) * max(dim.x, dim.y); // the sprite's own atlas cell
	ivec2 hi = lo + dim - 1;

	for (int y = -2; y <= 2; y++)
		for (int x = -2; x <= 2; x++)
			T[(y + 2) * 5 + (x + 2)] = fetchTexel(tp + ivec2(x, y), lo, hi, ckey);
#ifndef XBR // chosen when the shader is built (Context::createGamePipeline): one shader with both runs the steering kernel at half the speed
	return steerSample(tpf, tp, amount, ckey, soft, coverage);
}
#else
	vec4 A = tx(-1, -1), B = tx(0, -1), C = tx(1, -1);
	vec4 D = tx(-1, 0), E = tx(0, 0), F = tx(1, 0);
	vec4 G = tx(-1, 1), H = tx(0, 1), I = tx(1, 1);

	vec4 b = lum4(B, D, H, F);
	vec4 c = lum4(C, A, G, I);
	vec4 e = vec4(lum(E));
	vec4 d = b.yzwx, f = b.wxyz, g = c.zwxy, h = b.zwxy, i = c.wxyz;
	vec4 i4 = lum4(tx(2, 1), tx(1, -2), tx(-2, -1), tx(-1, 2));
	vec4 i5 = lum4(tx(1, 2), tx(2, -1), tx(-1, -2), tx(-2, 1));
	vec4 h5 = lum4(tx(0, 2), tx(2, 0), tx(0, -2), tx(-2, 0));
	vec4 f4 = h5.yzwx;

	vec2 fp = tpf - vec2(tp);
	float dl = clamp(max(fwidth(tpf.x), fwidth(tpf.y)), 0.05, 1.0); // texels per output pixel (freescale)
	vec4 delta = vec4(dl), deltaL = vec4(0.5 * dl, dl, 0.5 * dl, dl), deltaU = deltaL.yxwz;

	vec4 fx = vec4(1.0, -1.0, -1.0, 1.0) * fp.y + vec4(1.0, 1.0, -1.0, -1.0) * fp.x;
	vec4 fx_left = vec4(1.0, -1.0, -1.0, 1.0) * fp.y + vec4(0.5, 2.0, -0.5, -2.0) * fp.x;
	vec4 fx_up = vec4(1.0, -1.0, -1.0, 1.0) * fp.y + vec4(2.0, 0.5, -2.0, -0.5) * fp.x;

	vec4 lv0 = nev(e, f) * nev(e, h);
	vec4 lv1 = lv0 * clamp((1.0 - eqv(f, b)) * (1.0 - eqv(f, c)) + (1.0 - eqv(h, d)) * (1.0 - eqv(h, g))
		+ eqv(e, i) * clamp((1.0 - eqv(f, f4)) * (1.0 - eqv(f, i4)) + (1.0 - eqv(h, h5)) * (1.0 - eqv(h, i5)), 0.0, 1.0)
		+ eqv(e, g) + eqv(e, c), 0.0, 1.0);
	vec4 lv2_left = nev(e, g) * nev(d, g);
	vec4 lv2_up = nev(e, c) * nev(b, c);

	vec4 fx45i = clamp((fx + delta - vec4(1.5, 0.5, -0.5, 0.5) - 0.25) / (2.0 * delta), 0.0, 1.0);
	vec4 fx45 = clamp((fx + delta - vec4(1.5, 0.5, -0.5, 0.5)) / (2.0 * delta), 0.0, 1.0);
	vec4 fx30 = clamp((fx_left + deltaL - vec4(1.0, 1.0, -0.5, 0.0)) / (2.0 * deltaL), 0.0, 1.0);
	vec4 fx60 = clamp((fx_up + deltaU - vec4(2.0, 0.0, -1.0, 0.5)) / (2.0 * deltaU), 0.0, 1.0);

	vec4 wd1 = wdist(e, c, g, i, h5, f4, h, f);
	vec4 wd2 = wdist(h, d, i5, f, i4, b, e, i);

	vec4 edri = vec4(lessThanEqual(wd1, wd2)) * lv0;
	vec4 edr = vec4(lessThan(wd1, wd2)) * lv1;
	vec4 edr_left = vec4(lessThanEqual(XBR_LV2 * df(f, g), df(h, c))) * lv2_left * edr;
	vec4 edr_up = vec4(greaterThanEqual(df(f, g), XBR_LV2 * df(h, c))) * lv2_up * edr;

	vec4 mx = max(max(edr_left * fx30, edr_up * fx60), max(edr * fx45, edri * fx45i));
	vec4 px = vec4(lessThanEqual(df(e, f), df(e, h)));

	vec4 r1 = mix(mix(E, mix(H, F, px.x), mx.x), mix(B, D, px.z), mx.z);
	vec4 r2 = mix(mix(E, mix(F, B, px.y), mx.y), mix(D, H, px.w), mx.w);
	vec4 res = cdf(E, r1) >= cdf(E, r2) ? r1 : r2;

	coverage = res.a;
	if (soft && ckey) {
		ivec2 b0 = ivec2(floor(tpf - 0.5)) - tp;
		vec2 fb = tpf - 0.5 - vec2(tp + b0);
		vec4 t00 = pick(b0), t10 = pick(b0 + ivec2(1, 0)), t01 = pick(b0 + ivec2(0, 1)), t11 = pick(b0 + 1);
		float a = mix(mix(t00.a, t10.a, fb.x), mix(t01.a, t11.a, fb.x), fb.y);
		vec2 grad = vec2(mix(t10.a - t00.a, t11.a - t01.a, fb.y), mix(t01.a - t00.a, t11.a - t10.a, fb.x));
		coverage = max(coverage, clamp((a - 0.5) / max(length(grad), 1e-3) / dl + 0.5, 0.0, 1.0));
		if (res.a <= 0.0) { // fringe outside the xBR shape: color of the opaque texels around
			vec4 s = t00 + t10 + t01 + t11;
			return s.a > 0.0 ? s.rgb / s.a : vec3(0.0);
		}
	}
	if (res.a <= 0.0)
		return vec3(0.0);
	vec3 ref = res.rgb / res.a;
	if (amount <= 0.0)
		return ref;

	// Bilateral 4x4 around the sample point, weighted toward colors close to the xBR result.
	ivec2 i0 = ivec2(floor(tpf - 0.5)) - tp;
	vec2 fo = tpf - 0.5 - vec2(tp + i0);
	vec3 sum = vec3(0.0);
	float wsum = 0.0;
	for (int y = -2; y <= 2; y++)
		for (int x = -2; x <= 2; x++) {
			ivec2 o = ivec2(x, y) - i0; // i0 is -1 or 0: the 4x4 window lies inside the 5x5 texels
			if (any(lessThan(o, ivec2(-1))) || any(greaterThan(o, ivec2(2))))
				continue;
			vec4 t = tx(x, y);
			vec2 ds = vec2(o) - fo;
			vec3 dr = t.rgb - ref;
			float w = t.a * exp(-dot(ds, ds) * 0.9 - dot(dr, dr) * u_SpriteFilter.y);
			sum += t.rgb * w;
			wsum += w;
		}
	return wsum > 1e-5 ? mix(ref, sum / wsum, amount) : ref;
}
#endif

void main()
{
	if (u_Shadow.x > 0.0) {
		float r = texture(u_Texture, vec3(v_TexCoord, v_TexIds.x)).r;
		if (v_Flags.x == 1u && r == 0.0)
			discard; // cut by the art's alpha (sprites and walls)
		FragColor = vec4(u_Shadow.x);
		return;
	}

	if (v_Flags.y == 1u)
		FragColor = v_Color2;
	else
	{
		int cls = (v_TexIds.y >> 8) & 7;
		cls = cls == 7 ? 2 : min(cls, 4); // 7: roof, filtered as a floor
		bool ckey = v_Flags.x == 1u;
		vec4 color;

		// Animation interpolation: motion between the previous and current frame warps both toward time t.
		bool interp = v_InterpA.x > 0.5;
		int islot = int(v_InterpA.x + 0.5) - 1;
		float it = v_InterpA.y;
		vec2 iflow = interp ? interpFlow(islot, v_InterpP) : vec2(0.0);
		g_CurOffset = interp ? (1.0 - it) * iflow : vec2(0.0);

		float ca; // coverage of the current frame
		if (u_SpriteFilter.x > 0.0 && cls > 0) {
			float coverage;
			g_Class = cls;
			color = vec4(spriteSample(u_SpriteFilter.x * CLASS_STRENGTH[cls], ckey, cls == 1, coverage), 1.0);
			ca = ckey ? coverage : 1.0;
		} else {
			float red;
			if (interp) {
				ivec2 dim = ivec2(1 << (v_TexIds.y & 15), 1 << ((v_TexIds.y >> 4) & 15));
				ivec2 lo = (ivec2(floor(v_TexCoord * 512.0)) / max(dim.x, dim.y)) * max(dim.x, dim.y);
				red = texelFetch(u_Texture, ivec3(clamp(ivec2(floor(v_TexCoord * 512.0 + g_CurOffset)), lo, lo + dim - 1), v_TexIds.x), 0).r;
			} else
				red = texture(u_Texture, vec3(v_TexCoord, v_TexIds.x)).r;
			ca = (ckey && red == 0.0) ? 0.0 : 1.0;
			color = u_Palette[int(red * 255.0 + 0.5)];
		}

		if (interp) {
			// Blend in the previous frame (history slot past the atlas layers), carried forward by t * motion.
			int slot = islot;
			ivec2 lp = ivec2(floor(v_InterpP - it * iflow));
			int idx = 0;
			if (all(greaterThanEqual(lp, ivec2(0))) && all(lessThan(lp, ivec2(256))))
				idx = int(texelFetch(u_Texture, ivec3(lp + ivec2((slot & 1) * 256, ((slot >> 1) & 1) * 256), INTERP_FIRST_LAYER + slot / 4), 0).r * 255.0 + 0.5);
			float pa = (ckey && idx == 0) ? 0.0 : 1.0;
			float t = it;
			float cov = max(ca, step(0.5, pa * (1.0 - t))); // the current frame always shows; the old one lingers as it fades
			if (cov < 0.02)
				discard;
			vec3 pc = u_Palette[idx].rgb;
			color.rgb = (pa > 0.5 && ca > 0.0) ? mix(pc, color.rgb, t) : (ca > 0.0 ? color.rgb : pc);
			g_EdgeAlpha = cov;
		} else if (ca < (cls == 1 ? 0.02 : 0.5))
			discard; // tiles stay hard-edged: soft tile edges would leave seams between tiles
		else
			g_EdgeAlpha = cls == 1 ? ca : 1.0;

		FragColor = v_Color1 * color;
		FragColorAlbedo = color;
	}

	FragColor.r = u_Gamma[int(FragColor.r * 255)].r;
	FragColor.g = u_Gamma[int(FragColor.g * 255)].g;
	FragColor.b = u_Gamma[int(FragColor.b * 255)].b;
	int blend = (v_TexIds.y >> 11) & 3;
	FragColor.a = blend == 0 ? g_EdgeAlpha : (v_Flags.z == 1u ? v_Color2.a : 1.0); // blend 0 (opaque, alpha-blends for soft sprite edges): 1 except those
	if (((v_TexIds.y >> 13) & 1) != 0 && u_Player.z > 0.0) { // a wall D2 wanted faded: see-through only around the player
		vec2 d = (v_Flat - u_Player.xy + vec2(0.0, 40.0)) / vec2(55.0, 75.0); // ponytail: fixed body-sized ellipse (game px)
		FragColor.a *= mix(0.3, 1.0, smoothstep(0.75, 1.0, length(d)));
	}
	float raw_mx = max(FragColor.r, max(FragColor.g, FragColor.b)); // before effect dimming
	if (blend == 2 && ((v_TexIds.y >> 8) & 7) > 0)
		FragColor.rgb *= u_SpriteFilter.z * EFFECT_SPRITE; // world additive effects (spells): piles of particles stop clipping to white
	if (v_Flags.y == 1u || blend == 1)
		FragColorAlbedo = FragColor; // solid fills and multiply (shadows) darken the surface as-is
	else
		FragColorAlbedo = vec4(u_Gamma[int(FragColorAlbedo.r * 255)].r, u_Gamma[int(FragColorAlbedo.g * 255)].g, u_Gamma[int(FragColorAlbedo.b * 255)].b, FragColor.a);
	if (blend == 2)
		FragColorAlbedo = vec4(0.0); // additive adds nothing to the surface
	// Emitters: additive draws, plus bright saturated pixels on world sprites (fire, lightning, embers, poison);
	// white highlights are unsaturated and don't count. Solid fills (rain lines) never emit.
	float emit = 0.0;
	int cls_e = (v_TexIds.y >> 8) & 7;
	bool roof = cls_e == 7;
	if (roof)
		cls_e = 2;
	if (cls_e > 0 && cls_e != 5 && v_Flags.y != 1u) { // 5: weather (rain, splashes) never lights anything
		if (blend == 2)
			emit = (1.0 / EFFECT_SPRITE) * (cls_e == 6 ? smoothstep(0.35, 0.75, raw_mx) : 1.0); // light follows the slider only; big spells are tamed in PointLights
		else if (cls_e <= 3 && blend != 1) { // sprites, floors (lava, embers), walls
			float mx = max(FragColor.r, max(FragColor.g, FragColor.b));
			float sat = mx > 0.0 ? (mx - min(FragColor.r, min(FragColor.g, FragColor.b))) / mx : 0.0;
			emit = smoothstep(0.72, 0.92, mx) * smoothstep(0.45, 0.7, sat) * FragColor.a;
		}
	}
	// alpha: 1 floors (receive point-light shadows, relief), 0.5 walls (relief only), 0.2 standing sprites (cast contact
	// shading on the floor below), 0 glowing effects. Faint additive pixels (big soft aura glows) leave the floor under
	// them a floor, or their whole box shows.
	bool glow = blend == 2 && max(FragColor.r, max(FragColor.g, FragColor.b)) > 0.15;
	float surface = (cls_e == 1 && blend == 0) ? 0.2 : ((cls_e == 1 || glow) ? 0.0 : (cls_e == 3 ? 0.5 : (roof ? 0.9 : 1.0))); // roofs: floor, but no ground mist
	FragColorEmit = vec4(FragColor.rgb * emit, surface);
	// Height above the ground line and the surface kind: 0 floor, 1 upright card (units, props, pillars), 2/3 left/right
	// wall. Only opaque draws write it (the blend state keeps it for the rest), with the art's alpha.
	// Kinds 4 (foot for perspective only) and 5 (roof: height, floor kind) come from the perspective camera.
	float gk = v_Ground.y;
	bool gh = (gk > 0.5 && gk < 3.5) || (gk > 4.5 && gk < 5.5);
	FragHeight = vec4(gh ? max(v_Ground.x - v_Ground.z, 0.0) : 0.0, gk < 3.5 ? gk : (gk > 5.5 ? -1.0 : 0.0), 0.0, FragColor.a); // 6: water tile -> -1
	FragMotion = vec4(v_Motion, 0.0, FragColor.a);

	FragColorMap = vec4(0.0);
	if (v_Flags.w > 0u && v_Flags.w < 10u)
	{
		FragColorMap = vec4(FragColor.rgb, 0.9);
		if (v_Flags.w > 1u)
			FragColor = vec4(0.0);
	}

	FragColorMask = vec4(0.0);
	if(v_Flags.w == 10u)
		FragColorMask = FragColor;

	FragColorHD = vec4(0.0);
}

#endif
