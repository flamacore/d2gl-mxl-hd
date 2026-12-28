/*
	Emissive lighting pass: everything the game draws additively in the world (spells, fire, auras)
	was written to the emission buffer; its mip chain spreads that as soft colored light, which is
	applied to the unlit surface color so even dark areas pick up the light.
*/

#ifdef VERTEX

layout(location = 0) in vec2 Position;
layout(location = 1) in vec2 TexCoord;

uniform mat4 u_MVP;

uniform sampler2D u_SceneTexture;
uniform sampler2D u_AlbedoTexture;
uniform vec4 u_Lighting;

out vec2 v_TexCoord;
flat out float v_Ambient;

void main()
{
	gl_Position = u_MVP * vec4(Position, 0.0, 1.0);
	v_TexCoord = TexCoord;
	// How lit the scene is overall (daylight, night, a dark cave): the game's image against its unlit colors, a few taps
	// spread over the screen.
	float k = 0.0, a = 0.0;
	for (int i = 0; i < 9; i++) {
		vec2 uv = vec2(0.2 + 0.3 * float(i % 3), 0.25 + 0.25 * float(i / 3));
		k += dot(textureLod(u_SceneTexture, uv, 0.0).rgb, vec3(0.3, 0.59, 0.11));
		a += dot(textureLod(u_AlbedoTexture, uv, 0.0).rgb, vec3(0.3, 0.59, 0.11));
	}
	v_Ambient = clamp(k / max(a, 0.05), 0.0, 1.2) * (1.0 - min(u_Lighting.z * 0.4, 0.85));
}

// =============================================================
#elif FRAGMENT

layout(location = 0) out vec4 FragColor;
#ifdef TRACE // FragColor: lights 0..3
layout(location = 1) out vec4 FragColor2; // lights 4..7
layout(location = 2) out vec4 FragColor3; // lights 8..11
layout(location = 3) out vec4 FragAir;    // rgb light shafts, a how much of the sun is blocked
layout(location = 4) out vec4 FragMist;   // rgb the mist's light, a what shows through it
#endif

uniform sampler2D u_SceneTexture;
uniform sampler2D u_AlbedoTexture;
uniform sampler2D u_EmissionTexture;
uniform vec4 u_Lighting; // x: intensity, y: radius, z: darkness, w: ambient occlusion strength
uniform vec4 u_AOParams; // x: contact darkness, y: contact length (game px), z: cavity darkness, w: cavity radius (game px)
uniform float u_AOBlur;  // game px
uniform vec4 u_GI;       // x: bounced light strength, y: albedo mip of the surroundings, z: 1 / reach^2 (light radii)
uniform vec4 u_Wet;      // x: wetness, y: darkening, z: reflection strength, w: reflection length
uniform vec4 u_GameSize;
uniform int u_LightCount;
uniform vec4 u_LightPos[48];   // xy: game px (y up), z: radius, w: strength
uniform vec4 u_LightColor[48];      // w: shadow fade of the first u_ShadowParams.x (or u_Depth.w) lights
uniform vec4 u_LightHeight[48];     // x: 3D light height above its ground point (game px), smoothed on the CPU; y: shaft fade
uniform vec4 u_Origin;              // xy: camera scroll (game px): noise anchored to the world, not the screen
uniform sampler2D u_ShadowTexture;  // rgba: occlusion of lights 0..3
uniform sampler2D u_ShadowTexture2; // rgba: occlusion of lights 4..7
uniform sampler2D u_ShadowTexture3; // rgba: occlusion of lights 8..11
uniform sampler2D u_AirTexture;     // the trace pass's FragAir
uniform sampler2D u_MistTexture;    // the trace pass's FragMist
uniform vec4 u_ShadowParams;        // x: shadowed light count, y: strength, z: reach (light radii), w: relief
uniform int u_BlobCount;
uniform float u_BlobStrength;
uniform vec4 u_Blobs[64];           // xy: foot (game px, y up), z: radius, w: weight
uniform sampler2D u_HeightTexture;  // x: height above the ground (game px), y: kind (0 floor, 1 card, 2/3 left/right wall)
uniform vec4 u_Depth;               // x: 3D lighting on, y: traced shadow strength (0 off), z: occluder thickness, w: shadowed lights
uniform vec4 u_Depth2;              // x: light size (game px, soft shadows), y: shadow reach^2 (light radii), z: depth darkening, w: relief of walls and characters
uniform int u_DepthDebug;
uniform vec4 u_Persp;               // perspective camera: x distance D (game px, 0 off), y center x, z upward shift, w game height
uniform vec4 u_PerspK;              // x height nearness kh, y depth nearness ky, z zoom
uniform vec4 u_POM;                 // parallax occlusion: x bump depth (game px, 0 off)
uniform vec4 u_Fog;                 // ground mist: x density (0 off), y layer height (game px), z time (s), w start (0 center, 1 far edge)
uniform float u_Frame;              // noise offset per frame while TAA is on (it averages the noise out), else 0
uniform vec4 u_Bloom;               // x: light bloom strength (0 off), y: radius (extra mips), z: halos in the mist, w: mip of one game px
uniform vec4 u_Sun;                 // xyz: world direction toward the sun/moon, w: strength (0 off or indoors)
uniform vec4 u_Sun2;                // x: cloud shadows (0..1)
uniform vec4 u_SSAO;                // depth ambient occlusion: x strength (0 off), y radius (game px)
uniform vec4 u_SSR;                 // x: reflection strength (0 off), y: dry floor gloss, z: specular strength (0 off), w: shininess
uniform vec4 u_RT;                  // ray traced (rt_bridge): y AO, z bounced light, w floor reflection strength (0 off)
uniform sampler2D u_RTGI;           // rgb bounced light, a AO (effects size, upright rows)
uniform sampler2D u_RTRefl;         // rgb reflected light, a how much the ray hit (fades with length)
uniform vec4 u_Haze;                // x: distance haze strength (0 off), y: start (0 bottom of the screen, 1 top)
uniform vec4 u_Rim;                 // x: rim light strength on characters (0 off), y: width (game px)
uniform vec4 u_Tint;                // rgb: air color of the act (mist and haze), w: unused
uniform vec4 u_Round;               // rounded characters: x strength (0 off), y reach (game px)
uniform vec4 u_Shafts;              // light shafts: x air density (0 off), y sun shafts (0..1)
uniform vec4 u_Particles;           // floating particles: x density (0 off), y brightness, z fireflies (0..1, outdoors at night)
uniform vec4 u_Trace;               // trace pass: xy its px per game px, w: 1 = 3D shadows of the lights too; full-size pass: w 1 = the trace pass ran
uniform vec4 u_Water;               // x: water strength (0 off), y: ripple size (game px), z: ripple speed

in vec2 v_TexCoord;
flat in float v_Ambient; // how lit the scene is overall

// Height for surface relief: brightness of the unlit surface. D2's tiles were rendered from lit 3D scenes, so
// brightness slopes follow the stones' real bumps closely enough. Neighbours of another surface kind (a character
// on the floor, the floor around a character) count as flat so outlines don't emboss each other.
float g_Surface = 0.0; // surface tag of the pixel being lit
float reliefHeight(vec2 uv, float h0)
{
	if (abs(textureLod(u_EmissionTexture, uv, 0.0).a - g_Surface) > 0.1) // Lod: called in loops and branches (no derivatives there)
		return h0;
	return dot(textureLod(u_AlbedoTexture, uv, 0.0).rgb, vec3(0.3, 0.59, 0.11));
}

// Fake 3D. Screen (x, y up) + height h -> world (x, h, 2 * (y - h)): the foot of the pixel sits h below it on screen and
// ground depth runs twice as fast as screen y (isometric). The camera looks along -C, C = (0, 1, -2) / sqrt(5).
vec3 worldPos(vec2 s, float h) { return vec3(s.x, h, 2.0 * (s.y - h)); }

// Perspective camera (see the game vertex shader): flat-layout screen point s at height h <-> perspective screen
// (game px, y up here; Y below is y down). Nearness c = kh h + ky Y (tilt sets kh, ky), scale f = D / (D - c),
// screen = (cx + (x - cx) f, Y f - shift), then zoomed about the screen centre.
vec2 orthoToPersp(vec2 s, float h)
{
	if (u_Persp.x <= 0.0)
		return s;
	float Y = u_Persp.w - s.y;
	float f = u_Persp.x / max(u_Persp.x - u_PerspK.x * h - u_PerspK.y * Y, 0.2 * u_Persp.x);
	vec2 q = vec2(u_Persp.y + (s.x - u_Persp.y) * f, u_Persp.w - (Y * f - u_Persp.z));
	vec2 C = vec2(u_Persp.y, u_Persp.w * 0.5);
	return C + (q - C) * u_PerspK.z + vec2(u_PerspK.w, 0.0);
}

vec2 perspToOrtho(vec2 s, float h)
{
	if (u_Persp.x <= 0.0)
		return s;
	vec2 C = vec2(u_Persp.y, u_Persp.w * 0.5);
	s = C + (s - vec2(u_PerspK.w, 0.0) - C) / u_PerspK.z;
	float D = u_Persp.x;
	float A = u_Persp.w - s.y + u_Persp.z;
	float Y = A * (D - u_PerspK.x * h) / (D + u_PerspK.y * A);
	float f = D / (D - u_PerspK.x * h - u_PerspK.y * Y);
	return vec2(u_Persp.y + (s.x - u_Persp.y) / f, u_Persp.w - Y);
}

// Parallax occlusion (perspective camera only). Bump height 0..1: brightness against its surroundings (a blurred mip),
// so the tiles' baked large-scale lighting doesn't count as height; another surface counts as the lowest.
float pomHeight(vec2 uv, float tag)
{
	if (abs(textureLod(u_EmissionTexture, uv, 0.0).a - tag) > 0.1)
		return 0.0;
	float l = dot(textureLod(u_AlbedoTexture, uv, u_GI.y - 3.0).rgb, vec3(0.3, 0.59, 0.11)); // ~2 game px: no dither noise
	float m = dot(textureLod(u_AlbedoTexture, uv, u_GI.y).rgb, vec3(0.3, 0.59, 0.11));
	return clamp(0.5 + (l - m) * 5.0, 0.0, 1.0);
}

// The art already holds the isometric part of its bumps; the camera adds a lean of raised points away from (cx, above
// the top edge), growing with nearness (see the game vertex shader). Floors: height raises nearness by kh per px; walls:
// relief juts toward the camera, a weaker share of ky. The texel shown is where the view ray first dips under the bumps.
vec2 pomCoord(vec2 pp)
{
	float tag = textureLod(u_EmissionTexture, v_TexCoord, 0.0).a;
	if (u_POM.x <= 0.0 || u_Persp.x <= 0.0 || tag < 0.35)
		return v_TexCoord;
	vec2 C = vec2(u_Persp.y, u_Persp.w * 0.5);
	vec2 s0 = C + (pp - vec2(u_PerspK.w, 0.0) - C) / u_PerspK.z; // before zoom
	float Y = u_Persp.w - perspToOrtho(pp, 0.0).y;
	float k = tag > 0.75 ? u_PerspK.x : 0.35 * u_PerspK.y;
	vec2 lean = -vec2(s0.x - u_Persp.y, s0.y - u_Persp.w - u_Persp.z); // y up; flipped: bumps lean up the screen, which reads as depth
	vec2 delta = lean * (u_POM.x * k * u_PerspK.z / max(u_Persp.x - u_PerspK.y * Y, 0.2 * u_Persp.x)) / u_GameSize.xy;
	const int N = 24;
	float prev_layer = 1.0, prev_diff = -1.0, layer = 0.0;
	for (int i = 0; i <= N; i++) {
		float l = 1.0 - float(i) / float(N);
		float diff = pomHeight(v_TexCoord - delta * (l - 0.5), tag) - l;
		if (diff >= 0.0) {
			layer = i == 0 ? 1.0 : mix(prev_layer, l, prev_diff / (prev_diff - diff));
			break;
		}
		prev_layer = l;
		prev_diff = diff;
	}
	vec2 uv = v_TexCoord - delta * (layer - 0.5);
	return abs(textureLod(u_EmissionTexture, uv, 0.0).a - tag) > 0.1 ? v_TexCoord : uv;
}

// Is ray point Q hidden behind a card or wall drawn in front of it (nearer the camera, by less than its thickness)?
// Alpha-exact: only drawn pixels are in the height buffer.
float occludedAt(vec3 Q, vec2 px, out vec2 uv)
{
	vec2 sp = orthoToPersp(vec2(Q.x, Q.y + Q.z * 0.5), Q.y); // where Q shows on screen
	uv = sp * px;
	if (any(lessThan(uv, vec2(0.0))) || any(greaterThan(uv, vec2(1.0))))
		return 0.0;
	vec4 hb = textureLod(u_HeightTexture, uv, 0.0);
	if (hb.y < 0.5)
		return 0.0; // floors don't block
	// how much nearer the camera the surface drawn there is than Q (ortho: 2 (height there - Q's height)), in z units
	vec3 W = worldPos(perspToOrtho(sp, hb.x), hb.x);
	float behind = 0.4 * ((W.y - 2.0 * W.z) - (Q.y - 2.0 * Q.z));
	float thick = hb.y > 1.5 ? u_Depth.z * 3.0 : u_Depth.z;
	return smoothstep(0.5, 3.0, behind) * (1.0 - smoothstep(thick * 0.6, thick, behind));
}

// Shadow ray from P to the light, as a cone toward the light's disk (light size): three rays side by side, the outer
// two widening toward the light, give a soft penumbra that grows with the distance to the caster; per-pixel jitter
// smooths its steps.
float traceShadow(vec3 P, vec3 L3, float jitter, vec2 px, float size)
{
	vec3 D = L3 - P;
	float len = length(D);
	vec3 side = vec3(-D.z, 0.0, D.x);
	side = dot(side, side) > 1e-4 ? normalize(side) : vec3(1.0, 0.0, 0.0);
	float occ = 0.0;
	const int STEPS = 12;
	vec2 uv;
	for (int k = 0; k < STEPS; k++) {
		float t = (float(k) + jitter) / float(STEPS);
		float u = mix(3.0 / len, 0.94, t * t); // denser near the receiver: crisp contact
		vec3 Q = P + D * u;
		vec3 w = side * (size * u * (0.6 + 0.8 * jitter));
		float o = (occludedAt(Q, px, uv) + occludedAt(Q + w, px, uv) + occludedAt(Q - w, px, uv)) / 3.0;
		occ = max(occ, o);
		if (occ > 0.99)
			break;
	}
	return occ;
}

// Ground mist: 3D value noise, a few octaves, in world game px.
float hash3(vec3 p)
{
	p = fract(p * 0.3183099 + 0.1) * 17.0;
	return fract(p.x * p.y * p.z * (p.x + p.y + p.z));
}

float vnoise(vec3 x)
{
	vec3 i = floor(x), f = fract(x);
	f = f * f * (3.0 - 2.0 * f);
	const vec2 e = vec2(1.0, 0.0);
	return mix(mix(mix(hash3(i), hash3(i + e.xyy), f.x), mix(hash3(i + e.yxy), hash3(i + e.xxy), f.x), f.y),
		mix(mix(hash3(i + e.yyx), hash3(i + e.xyx), f.x), mix(hash3(i + e.yxx), hash3(i + e.xxx), f.x), f.y), f.z);
}

// Where mist lies: mostly at the far edge (up the screen), some at the sides, little near the camera.
float mistMask(vec3 Q)
{
	float zr = (Q.z - u_GameSize.y) / u_GameSize.y;
	float xr = (Q.x - 0.5 * u_GameSize.x) / (0.5 * u_GameSize.x);
	float r = length(vec2(xr * 0.75, zr > 0.0 ? zr : zr * 0.6));
	return smoothstep(u_Fog.w, u_Fog.w + 0.45, r);
}

// Mist density at screen-space world point Q (worldPos of the current view) offset to the world by o.
float mistDensity(vec3 Q, vec3 o)
{
	float H = u_Fog.y, t = u_Fog.z;
	float mask = mistMask(Q);
	if (mask <= 0.0)
		return 0.0;
	vec3 q = (Q + o) * vec3(1.0, 1.6, 1.0) / 80.0 + vec3(0.08, 0.015, 0.045) * t; // billows ~80 px, slow drift
	float n = 0.55 * vnoise(q) + 0.3 * vnoise(q * 2.03 + 7.1) + 0.15 * vnoise(q * 4.1 - 3.7 + vec3(0.0, 0.03 * t, 0.0));
	float bank = smoothstep(0.25, 0.65, vnoise(q * vec3(0.3, 0.0, 0.3) + 11.3)); // banks and clear stretches, not even dots
	float y = Q.y / H;
	// puffs with gaps between them; the tops erode into rounded billows
	return mask * bank * smoothstep(0.3, 0.68, n - 0.3 * y) * (1.0 - smoothstep(0.55, 1.0, y));
}

// Ground mist: march the view ray from the top of the layer down to this pixel's surface. The ray stays on this
// pixel, so a point at height y lies at worldPos(p, y): floors look through the whole layer, a character's legs
// through part of it, anything above the layer through none. Lit by the nearby lights (they glow in it) over an
// ambient taken from the surroundings and the darkness setting; brighter toward the tops.
// Only the ground (not roofs, tagged 0.9) and things with a known height. rgb: the mist's light, a: what shows through.
bool misty(vec2 hk, float surface) { return u_Fog.x > 0.0 && hk.x < u_Fog.y && (surface > 0.95 || hk.y > 0.5); }

vec4 mist(vec2 pp, float h, float jitter, vec2 px)
{
	const int STEPS = 8;
	float H = u_Fog.y;
	// Clear air along the whole ray (the middle of the screen): the edge mask grows outward, so its ends decide.
	if (max(mistMask(worldPos(perspToOrtho(pp, h), h)), mistMask(worldPos(perspToOrtho(pp, H), H))) <= 0.0)
		return vec4(0.0, 0.0, 0.0, 1.0);
	float dy = (H - h) / float(STEPS);
	float ds = dy * 2.236; // path length per step: the ray rises 1 per sqrt(5)
	vec3 o = vec3(-u_Origin.x, 0.0, -2.0 * u_Origin.y); // screen -> world anchored
	vec3 env = textureLod(u_AlbedoTexture, v_TexCoord, u_GI.y + 1.0).rgb;
	vec3 amb = mix(vec3(dot(env, vec3(0.3, 0.59, 0.11))), env, 0.35) * 1.5 * (1.0 - min(u_Lighting.z * 0.4, 0.85)) * u_Tint.rgb;
	float T = 1.0;
	vec3 acc = vec3(0.0);
	// halos only from lights this stretch of mist can see: one short shadow ray from mid-layer, or a fire behind a
	// wall glows on the wall's face
	float hv[12];
	vec3 Qm = worldPos(perspToOrtho(pp, 0.5 * (H + h)), 0.5 * (H + h));
	vec2 uvh;
	for (int i = 0; i < 12; i++) {
		hv[i] = 1.0;
		if (i >= u_LightCount || u_Bloom.z <= 0.0 || u_Depth.x <= 0.0)
			continue;
		vec3 V = worldPos(u_LightPos[i].xy, u_LightHeight[i].x) - Qm;
		if (dot(V, V) >= 2.25 * u_LightPos[i].z * u_LightPos[i].z)
			continue;
		for (int s = 0; s < 3; s++)
			hv[i] *= 1.0 - occludedAt(Qm + V * ((float(s) + jitter) * 0.28 + 0.06), px, uvh);
	}
	for (int k = 0; k < STEPS; k++) {
		float y = H - (float(k) + jitter) * dy;
		vec3 Q = worldPos(perspToOrtho(pp, y), y); // along the perspective ray
		float sigma = 0.03 * u_Fog.x * mistDensity(Q, o);
		if (sigma <= 0.0)
			continue;
		float a = 1.0 - exp(-sigma * ds);
		// halos: the mist around each of the strongest lights glows, out to 1.5 radii from the light itself
		vec3 halo = vec3(0.0);
		for (int i = 0; i < min(u_LightCount, 12) && u_Bloom.z > 0.0; i++) {
			vec3 V = worldPos(u_LightPos[i].xy, u_Depth.x > 0.0 ? u_LightHeight[i].x : 40.0) - Q;
			float x = dot(V, V) / (2.25 * u_LightPos[i].z * u_LightPos[i].z);
			halo += u_LightColor[i].rgb * u_LightPos[i].w * max(1.0 - x, 0.0) / (1.0 + 12.0 * x) * hv[i];
		}
		acc += T * a * (amb * (0.6 + 0.4 * y / H) + halo * (u_Bloom.z * u_Lighting.x * 0.6));
		T *= 1.0 - a;
	}
	return vec4(acc, T);
}

// Light shafts: thin air lit by the strongest lights and the sun, marched along this pixel's view ray from its surface
// up to 120 game px. Which lights shaft is decided on the CPU (sticky slots that fade, so they don't pop as lights come
// and go). Each sample checks a short shadow ray toward the light, so walls and characters cut dark
// stripes into the glow: beams through doorways, past pillars, between trees.
vec3 shafts(vec2 pp, float h, float jitter, vec2 px)
{
	if (u_Shafts.x <= 0.0 || u_Depth.x <= 0.0 || h >= 120.0)
		return vec3(0.0);
	const int STEPS = 6;
	float dy = (120.0 - h) / float(STEPS);
	float k_out = u_Shafts.x * u_Lighting.x * dy * 0.012;
	vec3 acc = vec3(0.0);
	vec2 uvd;
	for (int k = 0; k < STEPS; k++) {
		float y = h + (float(k) + jitter) * dy;
		vec3 Q = worldPos(perspToOrtho(pp, y), y);
		for (int i = 0; i < u_LightCount; i++) {
			float sw = u_LightHeight[i].y;
			if (sw <= 0.0)
				continue;
			vec3 L3 = worldPos(u_LightPos[i].xy, u_LightHeight[i].x);
			vec3 V = L3 - Q;
			float x = dot(V, V) / (4.0 * u_LightPos[i].z * u_LightPos[i].z); // out to 2 radii
			if (x >= 1.0)
				continue;
			float g = u_LightPos[i].w * (1.0 - x) * (1.0 - x) / (1.0 + 10.0 * x) * sw * k_out;
			float vis = 1.0;
			for (int s = 0; s < 4 && g > 5e-4; s++) // under an eighth of a colour step: lit or not makes no difference
				vis *= 1.0 - occludedAt(Q + V * ((float(s) + jitter) * 0.22 + 0.04), px, uvd);
			acc += u_LightColor[i].rgb * (g * vis);
		}
		if (u_Sun.w > 0.0 && u_Shafts.y > 0.0) {
			float vis = 1.0;
			for (int s = 0; s < 4; s++)
				vis *= 1.0 - occludedAt(Q + u_Sun.xyz * ((float(s) + jitter) * 50.0 + 4.0), px, uvd);
			acc += vec3(0.35) * v_Ambient * u_Tint.rgb * (u_Sun.w * u_Shafts.y * k_out * vis);
		}
	}
	return acc;
}

// The trace pass's soft images read at full size: the four texels around, those on another surface (a character in
// front of the floor) weighted out by their height, so nothing bleeds over outlines.
void airAt(float h, out vec4 air, out vec4 fog)
{
	vec2 sz = vec2(textureSize(u_AirTexture, 0));
	vec2 q = v_TexCoord * sz - 0.5, f = fract(q);
	air = vec4(0.0), fog = vec4(0.0);
	float ws = 0.0;
	for (int i = 0; i < 4; i++) {
		ivec2 o = ivec2(i & 1, i >> 1), c = clamp(ivec2(floor(q)) + o, ivec2(0), ivec2(sz) - 1);
		float hc = textureLod(u_HeightTexture, (vec2(c) + 0.5) / sz, 0.0).x; // what the pass read there
		float w = (o.x == 1 ? f.x : 1.0 - f.x) * (o.y == 1 ? f.y : 1.0 - f.y) * exp(-0.2 * abs(hc - h)) + 1e-4;
		air += texelFetch(u_AirTexture, c, 0) * w;
		fog += texelFetch(u_MistTexture, c, 0) * w;
		ws += w;
	}
	air /= ws, fog /= ws;
}

#ifdef TRACE
// The trace pass: soft effects that need many height reads, once at the effects size. A program of its own: in one
// shader with the full-size pass both run slower (the trace pass 40%).
void main()
{
	vec2 pp = v_TexCoord * u_GameSize.xy;
	vec4 hk = textureLod(u_HeightTexture, v_TexCoord, 0.0);
	vec2 tpx = 1.0 / u_GameSize.xy;
	vec3 TP = worldPos(perspToOrtho(pp, hk.x), hk.x);
	vec2 twq = floor(gl_FragCoord.xy - floor(u_Origin.xy * u_Trace.xy + 0.5));
	float tj = fract(52.9829189 * fract(dot(twq, vec2(0.06711056, 0.00583715))) + u_Frame * 0.618034);
	float o[12];
	for (int i = 0; i < 12; i++) {
		o[i] = 0.0;
		if (u_Trace.w > 0.0 && i < int(u_Depth.w)) {
			vec3 L3 = worldPos(u_LightPos[i].xy, u_LightHeight[i].x);
			vec3 V = L3 - TP;
			if ((V.x * V.x + 0.64 * V.z * V.z + 0.1 * V.y * V.y) / (u_LightPos[i].z * u_LightPos[i].z) < u_Depth2.y)
				o[i] = traceShadow(TP, L3, tj, tpx, u_Depth2.x);
		}
	}
	FragColor = vec4(o[0], o[1], o[2], o[3]);
	FragColor2 = vec4(o[4], o[5], o[6], o[7]);
	FragColor3 = vec4(o[8], o[9], o[10], o[11]);
	float sun = u_Sun.w > 0.0 && u_Depth.x > 0.0 ? traceShadow(TP, TP + u_Sun.xyz * 400.0, tj, tpx, 6.0) : 0.0;
	FragAir = vec4(shafts(pp, hk.x, tj, tpx), sun);
	FragMist = misty(hk.xy, textureLod(u_EmissionTexture, v_TexCoord, 0.0).a) ? mist(pp, hk.x, tj, tpx) : vec4(0.0, 0.0, 0.0, 1.0);
}

#else
void main()
{
	vec2 pp = v_TexCoord * u_GameSize.xy;
	vec4 hk = textureLod(u_HeightTexture, v_TexCoord, 0.0);
	vec2 tc = pomCoord(pp); // texture reads of the surface go through the parallax
	vec3 scene = texture(u_SceneTexture, tc).rgb;
	vec3 albedo = texture(u_AlbedoTexture, tc).rgb;

	// Point lights: round, smooth falloff, flattened a bit vertically (isometric ground).
	// p: this pixel in the flat layout the game (and its lights, shadows, blobs) works in; pp: on screen.
	vec2 p = perspToOrtho(pp, hk.x);
	vec2 uvo = p / u_GameSize.xy; // the 2D shadow masks are drawn in the flat layout

	// Shadow mask, lightly blurred (one game px), only on surfaces that receive shadows.
	float surface = texture(u_EmissionTexture, tc).a; // 1 floor, 0.5 wall, 0.2 sprite, 0 glow
	g_Surface = surface;
	float occ_w = surface > 0.35 ? surface : 0.0; // floors full, walls half (as before), sprites none
	vec4 occ = min(texture(u_ShadowTexture, uvo), 1.0) * occ_w;
	vec4 occ2 = min(texture(u_ShadowTexture2, uvo), 1.0) * occ_w;
	vec4 occ3 = min(texture(u_ShadowTexture3, uvo), 1.0) * occ_w;
	vec4 tr[3]; // traced 3D shadows (trace pass), read where this pixel is on screen
	if (u_Depth.y > 0.0) {
		tr[0] = texture(u_ShadowTexture, v_TexCoord);
		tr[1] = texture(u_ShadowTexture2, v_TexCoord);
		tr[2] = texture(u_ShadowTexture3, v_TexCoord);
	}
	float receiver = step(0.75, surface); // floors: blob shadows, contact shading
	vec2 px = 1.0 / u_GameSize.xy;
	float h0 = dot(albedo, vec3(0.3, 0.59, 0.11));

	// Ambient occlusion. Contact: floor just below a wall's or standing sprite's lower edge (screen up = +y) darkens,
	// grounding walls, props and rubble. Cavity: floor and wall texels darker than their surroundings (cracks, mortar,
	// carvings) sink in. ponytail: no depth buffer; both are read off the surface tags and the brightness height.
	float ao = 0.0;
	if (u_Lighting.w > 0.0 && surface > 0.35) {
		float blur = u_AOBlur;
		if (receiver > 0.5) {
			// three columns (blur apart) soften the wall outline's steps
			float len = u_AOParams.y;
			for (int c = -1; c <= 1; c++) {
				for (int k = 1; k <= 6; k++) {
					float d = len * float(k * k) / 36.0;
					float s = textureLod(u_EmissionTexture, tc + vec2(float(c) * blur, d) * px, 0.0).a;
					if (s > 0.1 && s < 0.75) {
						ao += (1.0 - d / len) / 3.0;
						break;
					}
				}
			}
		}
		// cavity: (blurred) center vs. a ring around it
		float hc = h0;
		if (blur > 0.0)
			hc = (h0 + reliefHeight(tc + vec2(blur, 0.0) * px, h0) + reliefHeight(tc - vec2(blur, 0.0) * px, h0) +
				reliefHeight(tc + vec2(0.0, blur) * px, h0) + reliefHeight(tc - vec2(0.0, blur) * px, h0)) / 5.0;
		float ring = 0.0;
		float r = max(u_AOParams.w, blur + 1.0);
		for (int k = 0; k < 8; k++) {
			vec2 o = vec2(cos(float(k) * 0.785398), sin(float(k) * 0.785398)) * r;
			ring += reliefHeight(tc + o * px, h0);
		}
		float cavity = clamp((ring / 8.0 - hc) * 4.0, 0.0, 1.0);
		ao = 1.0 - (1.0 - ao * u_AOParams.x) * (1.0 - cavity * u_AOParams.z);
		ao *= u_Lighting.w;
	}

	// Surface normal from the brightness slope: floors on one control, walls and characters (opaque sprites) on another.
	vec3 n = vec3(0.0, 0.0, 1.0);
	float relief = surface > 0.75 ? u_ShadowParams.w : surface > 0.1 ? u_Depth2.w : 0.0;
	if (relief > 0.0) {
		// Slope over 1 and 2 px: the wider one calms the tiles' dithering into broader bumps.
		vec2 dx = vec2(px.x, 0.0), dy = vec2(0.0, px.y);
		float gx = reliefHeight(tc + dx, h0) - reliefHeight(tc - dx, h0) + 0.5 * (reliefHeight(tc + 2.0 * dx, h0) - reliefHeight(tc - 2.0 * dx, h0));
		float gy = reliefHeight(tc + dy, h0) - reliefHeight(tc - dy, h0) + 0.5 * (reliefHeight(tc + 2.0 * dy, h0) - reliefHeight(tc - 2.0 * dy, h0));
		n = normalize(vec3(-gx * relief, -gy * relief, 1.0)); // y up, like p and the light positions
	}
	// Water (animated floor tiles that don't glow, so not lava): ripples from drifting noise, anchored to the world.
	vec3 e_here = textureLod(u_EmissionTexture, tc, 0.0).rgb;
	float water = (u_Water.x > 0.0 && hk.y < -0.5 && max(e_here.r, max(e_here.g, e_here.b)) < 0.1) ? u_Water.x : 0.0;
	if (water > 0.0) {
		vec2 wp = (vec2(p.x - u_Origin.x, 2.0 * (p.y - u_Origin.y)) / u_Water.y); // ground plane, world anchored
		float wt = u_Fog.z * u_Water.z;
		vec3 q0 = vec3(wp.x, wt, wp.y);
		float w0 = vnoise(q0) + 0.5 * vnoise(q0 * 2.3 + vec3(3.1, 0.7 * wt, 1.7));
		float wx = vnoise(q0 + vec3(0.15, 0.0, 0.0)) + 0.5 * vnoise((q0 + vec3(0.15, 0.0, 0.0)) * 2.3 + vec3(3.1, 0.7 * wt, 1.7));
		float wy = vnoise(q0 + vec3(0.0, 0.0, 0.15)) + 0.5 * vnoise((q0 + vec3(0.0, 0.0, 0.15)) * 2.3 + vec3(3.1, 0.7 * wt, 1.7));
		n = normalize(vec3(-(wx - w0) * 3.0, -(wy - w0) * 1.5, 1.0)); // screen y covers twice the ground depth
	}
	// Rounded characters: a sprite's outline read as the rim of a rounded body. Near an edge the normal turns toward it
	// (out to the reach), so lights shade one side and leave the other; the middle faces the camera.
	bool rounded = u_Round.x > 0.0 && abs(surface - 0.2) < 0.1;
	if (rounded) {
		vec2 pv = vec2(0.0);
		for (int k = 0; k < 8; k++) {
			vec2 dir = vec2(cos(float(k) * 0.785398), sin(float(k) * 0.785398));
			for (int j = 1; j <= 3; j++) {
				if (abs(textureLod(u_EmissionTexture, tc + dir * (u_Round.y * float(j) / 3.0) * px, 0.0).a - 0.2) > 0.1) {
					pv += dir * (1.0 - float(j - 1) / 3.0);
					break;
				}
			}
		}
		n = normalize(vec3(n.xy / max(n.z, 0.2) + pv * (u_Round.x / 3.0), 1.0));
	}

	// 3D: position and normal of this pixel. Normals: floor up, cards face the camera, walls face out along their base.
	int kind = u_Depth.x > 0.0 ? int(hk.y + 0.5) : 0;
	vec3 P = worldPos(p, hk.x);
	vec3 N = vec3(0.0, 1.0, 0.0), T = vec3(1.0, 0.0, 0.0), B = vec3(0.0, 0.0, 1.0);
	if (kind == 1) { N = vec3(0.0, 0.4472, -0.8944); B = vec3(0.0, 0.8944, 0.4472); }
	else if (kind == 2) { N = vec3(0.7071, 0.0, -0.7071); T = vec3(0.7071, 0.0, 0.7071); B = vec3(0.0, 1.0, 0.0); }
	else if (kind == 3) { N = vec3(-0.7071, 0.0, -0.7071); T = vec3(0.7071, 0.0, -0.7071); B = vec3(0.0, 1.0, 0.0); }
	vec3 N0 = N; // unbumped
	N = normalize(N * n.z + T * n.x + B * n.y); // relief bumps in the surface's own frame
	// Walls and characters: their soft (wrapped) shading barely moves with the normal, so their bumps get a term of
	// their own: how much more (or less) a bump faces each light than the flat surface, with real gain. It also shapes
	// the game's own lighting on them, which is most of their brightness.
	bool obj_relief = (relief > 0.0 || rounded) && surface < 0.75;
	float bump_sum = 0.0, bump_w = 0.0;
	// Per-pixel noise for the shadow rays, anchored to the world: it scrolls with the ground instead of crawling over it.
	// With TAA on it also steps every frame (golden ratio), so TAA averages it: no dither on thin or fading shadows.
	vec2 rs = vec2(textureSize(u_HeightTexture, 0)) * px; // render px per game px
	vec2 wq = floor(gl_FragCoord.xy - floor(u_Origin.xy * rs + 0.5));
	float jitter = fract(52.9829189 * fract(dot(wq, vec2(0.06711056, 0.00583715))) + u_Frame * 0.618034);
	// Depth: ground depth of the pixel's foot relative to the screen center (0) and top edge (1).
	float far = clamp((P.z - u_GameSize.y) / u_GameSize.y, 0.0, 1.0);
	if (u_DepthDebug != 0) {
		vec3 kc = kind == 0 ? vec3(0.3) : (kind == 1 ? vec3(1.0, 0.6, 0.2) : (kind == 2 ? vec3(0.3, 0.6, 1.0) : vec3(0.3, 1.0, 0.5)));
		float nearness = 1.0 - clamp(P.z / (2.0 * u_GameSize.y), 0.0, 1.0); // bottom of the screen 1, top 0
		FragColor = vec4(kc * (0.35 + 0.65 * clamp(hk.x / 128.0, 0.0, 1.0)) * (0.25 + 0.75 * nearness), 1.0);
		return;
	}

	// Wet ground: water collects in the cracks (darker than their surroundings) and everywhere a little.
	vec3 around = textureLod(u_AlbedoTexture, tc, u_GI.y).rgb;
	float wet = 0.0;
	if (u_Wet.x > 0.0 && receiver > 0.5)
		wet = u_Wet.x * clamp(0.45 + (dot(around, vec3(0.3, 0.59, 0.11)) - h0) * 6.0, 0.0, 1.0);
	wet = max(wet, water); // water: darker, mirrors, light streaks
	vec3 refl = vec3(0.0);
	vec3 spec = vec3(0.0);

	vec3 sum = vec3(0.0);
	vec3 bounce = vec3(0.0);
	float blocked = 0.0; // how much of the nearby light is shadowed: also dims the game's own lighting there
	for (int i = 0; i < u_LightCount; i++) {
		vec2 d = (p - u_LightPos[i].xy) * vec2(1.0, 1.6);
		float x = dot(d, d) / (u_LightPos[i].z * u_LightPos[i].z);
		vec3 L3 = vec3(0.0);
		if (u_Depth.x > 0.0) {
			// 3D: the pool sits on the ground under the light (not under its glow on screen); height counts a little.
			L3 = worldPos(u_LightPos[i].xy, u_LightHeight[i].x);
			vec3 V = L3 - P;
			x = (V.x * V.x + 0.64 * V.z * V.z + 0.1 * V.y * V.y) / (u_LightPos[i].z * u_LightPos[i].z);
		}
		float a = max(1.0 - x, 0.0);
		float f = u_LightPos[i].w * a * a / (1.0 + 6.0 * x);
		float o = i < int(u_ShadowParams.x) ? (i < 4 ? occ[i] : (i < 8 ? occ2[i - 4] : occ3[i - 8])) * u_LightColor[i].w : 0.0;
		float shade;
		float bump = 0.0;
		if (u_Depth.x > 0.0) {
			vec3 ldir = normalize(L3 - P);
			bump = dot(N, ldir) - dot(N0, ldir);
			if (kind == 0)
				shade = clamp(dot(N, ldir) / max(ldir.y, 0.2), 0.0, 2.5); // vs. flat ground: average brightness kept
			else if (kind == 1)
				shade = clamp((0.55 + 0.45 * dot(N, ldir)) / 0.75, 0.0, 1.4); // cards: wrapped, backlit ones keep some
			else
				shade = clamp(0.45 + 0.55 * dot(N, ldir), 0.0, 1.0) * 1.35; // walls: the facing side brightest, grazing still lit
			o = 0.0;
			if (u_Depth.y > 0.0 && i < min(int(u_Depth.w), 12) && x < u_Depth2.y) // sticky shadow slots, faded in and out
				o = tr[i / 4][i % 4] * u_Depth.y * u_LightColor[i].w; // out to reach x radius: also dims the game's own light
			if (u_SSR.z > 0.0) { // specular: Blinn-Phong on the bumped normal, the view toward the camera
				vec3 hv = normalize(ldir + vec3(0.0, 0.4472, -0.8944));
				spec += u_LightColor[i].rgb * f * (1.0 - o) * pow(max(dot(N, hv), 0.0), u_SSR.w);
			}
		} else {
			// Relief: slopes facing the light brighten, slopes facing away darken (flat ground unchanged).
			// Light ~48 game px up; screen y on the ground covers twice the distance (isometric).
			vec3 ld = normalize(vec3((u_LightPos[i].xy - p) * vec2(1.0, 2.0), 48.0));
			shade = clamp(dot(n, ld) / (n.z * max(ld.z, 0.2)), 0.0, 2.5); // vs. flat ground: average brightness kept
			bump = dot(n, ld) - ld.z;
		}
		if (obj_relief) {
			if (u_Depth.x <= 0.0)
				shade = 1.0;
			shade *= clamp(1.0 + 3.0 * bump, 0.15, 2.5);
			bump_sum += bump * f;
			bump_w += f;
		}
		// Relief shadows: march the brightness height toward the light; bumps shadow the cracks behind them, long
		// when the light is low (far), none right under it. Height: up to 4 game px per relief unit.
		if (relief > 0.0 && f > 0.003 && surface > 0.35) { // floors and walls: on characters it would speckle
			vec2 toL = u_LightPos[i].xy - p;
			float dist = length(toL * vec2(1.0, 2.0));
			vec2 dir = toL / max(length(toL), 1e-3);
			float rise = 48.0 / max(dist, 1.0); // light height over ground distance, per px
			float H = 4.0 * relief, base_h = h0 * H, rs = 0.0;
			for (int k = 1; k <= 5; k++) {
				float s = float(k) * 1.25;
				float hs = reliefHeight(tc + dir * s * px, h0) * H;
				rs = max(rs, clamp((hs - base_h - s * rise) * 0.6, 0.0, 1.0));
			}
			shade *= 1.0 - 0.85 * rs;
		}
		sum += u_LightColor[i].rgb * f * (1.0 - o) * shade;
		// Bounced light: reaches further than the direct pool and ignores shadows (it comes from all around).
		float xb = x * u_GI.z;
		float ab = max(1.0 - xb, 0.0);
		bounce += u_LightColor[i].rgb * u_LightPos[i].w * ab * ab / (1.0 + 6.0 * xb);
		// Reflection in wet ground: a streak below the light, mirrored about the ground under it (light ~40 game px
		// up), wobbling with the surface texture.
		if (wet > 0.0) {
			vec2 rd = p - (u_LightPos[i].xy - vec2(0.0, 80.0));
			rd.x += (h0 - dot(around, vec3(0.3, 0.59, 0.11))) * 30.0;
			float rs = exp(-rd.x * rd.x / 70.0 - rd.y * rd.y / (900.0 * u_Wet.w * u_Wet.w));
			refl += u_LightColor[i].rgb * min(u_LightPos[i].w, 1.5) * rs * (1.0 - o);
		}
		// Shadows read far beyond the bright pool (reach x radius): what they darken there is the game's own
		// lighting, which is what makes them visible and long like under a real lamp.
		blocked = max(blocked, min(u_LightPos[i].w, 1.0) * clamp(1.0 - x / (u_ShadowParams.z * u_ShadowParams.z), 0.0, 1.0) * o);
	}
	float m = max(sum.r, max(sum.g, sum.b));
	vec3 light = sum / (m + 1e-4) * (m * 2.0 / (m + 1.0)); // 1 torch -> 1.0, many sources cap at 2.0
	vec3 lit = albedo * light * (u_Lighting.x * 0.6);
	if (u_GI.x > 0.0) { // tinted by the surroundings' color: grass throws green, a red carpet red
		float bm = max(bounce.r, max(bounce.g, bounce.b));
		lit += albedo * (bounce / (bm + 1e-4) * (bm * 2.0 / (bm + 1.0))) * min(around * 2.5, 1.0) * (u_GI.x * u_Lighting.x * 0.35);
	}

	// Darken the game's own image (gamma curve keeps highlights) so added light has room;
	// emitters themselves stay bright.
	vec3 e0 = texture(u_EmissionTexture, tc).rgb;
	float emitter = smoothstep(0.1, 0.5, max(e0.r, max(e0.g, e0.b))); // faint glows don't undarken their whole box
	float d = u_Lighting.z;
	vec3 dark = pow(scene, vec3(1.0 + d * 0.8)) * (1.0 - min(d * 0.4, 0.85));

	// Contact blobs: soft, round darkening under each character's feet.
	float contact = 0.0;
	for (int i = 0; i < u_BlobCount; i++) {
		vec2 bd = (p - u_Blobs[i].xy) * vec2(1.0, 2.0) / u_Blobs[i].z;
		float r = 1.0 - smoothstep(0.0, 1.0, length(bd));
		contact = max(contact, u_Blobs[i].w * r * (2.0 - r)); // full under the feet, fading out softly
	}
	vec3 base = mix(dark, scene, emitter) * (1.0 - max(u_ShadowParams.y * blocked, contact * u_BlobStrength * receiver) * (1.0 - emitter));
	if (obj_relief && bump_w > 0.0) // the game's own light comes from about the same lights: bumps shape it too
		base *= clamp(1.0 + 2.0 * (bump_sum / bump_w) * min(bump_w * 4.0, 1.0), 0.5, 1.6);

	vec4 air = vec4(0.0), fog = vec4(0.0, 0.0, 0.0, 1.0); // light shafts, sun shadow, mist
	if (u_Trace.w > 0.0)
		airAt(hk.x, air, fog);

	// Sun/moon outdoors: a directional light. The game's own image already holds the daylight or moonlight, so the sun
	// shapes it instead of adding to it: faces toward it brighter, faces away and its traced shadows darker, cloud
	// shadows drifting over everything. ponytail: screen space, so casters off screen cast nothing.
	if (u_Sun.w > 0.0 && u_Depth.x > 0.0) {
		vec3 S = u_Sun.xyz;
		float sh;
		if (kind == 0)
			sh = clamp(dot(N, S) / max(S.y, 0.2), 0.0, 2.0);
		else if (kind == 1)
			sh = clamp((0.55 + 0.45 * dot(N, S)) / 0.75, 0.0, 1.4);
		else
			sh = clamp(0.45 + 0.55 * dot(N, S), 0.0, 1.0) * 1.35;
		float sunlit = 1.0 - air.a;
		vec2 wo = vec2(P.x - u_Origin.x, P.z - 2.0 * u_Origin.y); // world anchored, like the mist
		float cloud = smoothstep(0.4, 0.75, vnoise(vec3(wo.x / 420.0 + u_Fog.z * 0.015, 0.0, wo.y / 840.0 + u_Fog.z * 0.006)));
		sunlit *= 1.0 - u_Sun2.x * cloud;
		base *= mix(1.0, 0.45 + 0.75 * sh * sunlit, u_Sun.w * (1.0 - emitter));
	}

	// Depth ambient occlusion: how much of the hemisphere over the surface the height buffer's 3D points close off
	// (8 taps on a spiral turned by the per-pixel noise). Catches what contact and cavity shading can't: characters
	// against walls, between legs and gear, props in corners.
	if (u_SSAO.x > 0.0 && u_Depth.x > 0.0 && surface > 0.1) {
		float R = u_SSAO.y, sum_a = 0.0;
		for (int k = 0; k < 8; k++) {
			float a = (float(k) + jitter) * 2.3999632;
			vec2 suv = v_TexCoord + vec2(cos(a), sin(a)) * (R * sqrt((float(k) + 0.5) / 8.0)) * px;
			float sh = textureLod(u_HeightTexture, suv, 0.0).x;
			vec3 v = worldPos(perspToOrtho(suv * u_GameSize.xy, sh), sh) - P;
			float dist = length(v);
			sum_a += max(dot(N0, v) / max(dist, 1e-3) - 0.2, 0.0) * (1.0 - smoothstep(R, 2.5 * R, dist));
		}
		ao = 1.0 - (1.0 - ao) * (1.0 - min(sum_a / 8.0 * 2.5, 1.0) * u_SSAO.x);
	}

	// Ray traced: occlusion over the hemisphere, one bounce of what the rays hit (in Depth AO's and Bounced Light's place).
	vec2 ruv = vec2(v_TexCoord.x, 1.0 - v_TexCoord.y); // the ray-traced images are upright
	if (u_RT.y > 0.0 || u_RT.z > 0.0) {
		vec4 g = texture(u_RTGI, ruv);
		ao = 1.0 - (1.0 - ao) * (1.0 - clamp(g.a, 0.0, 1.0) * u_RT.y);
		lit += albedo * g.rgb * (0.6 * u_RT.z) * (1.0 - emitter);
	}

	// wet ground: darker, but light pools keep more (sheen)
	vec3 color = (base * (1.0 - wet * u_Wet.y) + lit * (1.0 - wet * u_Wet.y * 0.5)) * (1.0 - ao);
	color += refl * wet * u_Wet.z * 1.5; // the water reflects the light itself, not the ground's color
	if (u_SSR.z > 0.0) { // highlights: stronger on wet ground
		float sm = max(spec.r, max(spec.g, spec.b));
		color += spec / (1.0 + sm) * (u_SSR.z * u_Lighting.x * 0.6 * (0.35 + 1.65 * wet)) * (1.0 - ao) * (1.0 - emitter);
	}

	// Screen-space reflections on the floor: the view ray mirrored about the ground rises 1 for every 2 it goes deeper,
	// straight up the screen; the first point that passes behind a wall or character drawn there is what the floor
	// shows. Wet ground mirrors, dry ground has a faint sheen; ripples from the relief normal, faded with distance.
	if ((u_SSR.x > 0.0 || water > 0.0) && u_Depth.x > 0.0 && kind == 0 && receiver > 0.5) {
		float gloss = max(max(wet, u_SSR.y), water * 1.5);
		vec3 R = vec3(n.x * 0.6, 1.0, 2.0 + n.y * 0.6);
		const int STEPS = 16;
		vec2 huv;
		for (int k = 0; k < STEPS; k++) {
			float t = 120.0 * pow((float(k) + jitter) / float(STEPS), 1.5) + 1.0;
			if (occludedAt(P + R * t, px, huv) > 0.3) {
				vec3 rc = textureLod(u_SceneTexture, huv, 0.0).rgb;
				vec3 re = textureLod(u_EmissionTexture, huv, 0.0).rgb;
				rc = mix(pow(rc, vec3(1.0 + d * 0.8)) * (1.0 - min(d * 0.4, 0.85)), rc, smoothstep(0.1, 0.5, max(re.r, max(re.g, re.b)))); // as dark as drawn
				vec2 edge = min(huv, 1.0 - huv);
				float a = gloss * max(u_SSR.x, water) * (1.0 - t / 121.0) * smoothstep(0.0, 0.05, min(edge.x, edge.y));
				color = mix(color, rc, clamp(a * 0.6, 0.0, 0.85) * (1.0 - emitter));
				break;
			}
		}
	}
	if (u_RT.w > 0.0 && kind == 0 && receiver > 0.5) { // ray-traced floor reflections (in the screen-space ones' place)
		vec4 r = texture(u_RTRefl, ruv);
		float gloss = clamp(max(max(wet, u_SSR.y), water * 1.5), 0.0, 1.0);
		color = mix(color, r.rgb, clamp(r.a * u_RT.w * mix(0.4, 1.0, gloss), 0.0, 0.85) * (1.0 - emitter));
	}
	if (u_Depth.x > 0.0) // depth darkening: the far half of the screen fades toward black (lights keep some)
		color *= 1.0 - u_Depth2.z * smoothstep(0.0, 1.0, far) * (1.0 - 0.5 * emitter);

	float amb_k = v_Ambient; // haze, rim light and fireflies follow how lit the scene is
	if (misty(hk.xy, surface)) { // the mist glows with the light on this pixel too
		vec3 glow = light * (u_Lighting.x * 0.45);
		color = mix(color, color * fog.a + fog.rgb + glow * (1.0 - fog.a), 1.0 - emitter); // spells shine through
	}
	color += air.rgb * (1.0 - emitter); // light shafts

	// Floating particles: dust in the light, sparks near fires (lit by their color), fireflies outdoors at night. One
	// mote per world cell on six layers above the ground, drifting slowly; only those in front of this pixel's surface.
	if (u_Particles.x > 0.0 && u_Depth.x > 0.0) {
		vec2 wo = vec2(-u_Origin.x, -2.0 * u_Origin.y);
		float t = u_Fog.z;
		vec3 pacc = vec3(0.0);
		float night = u_Sun.w > 0.0 ? clamp(1.0 - amb_k / 0.45, 0.0, 1.0) : 0.0; // fireflies: outdoors, at night
		for (int L = 0; L < 6; L++) {
			float y = 10.0 + float(L) * 15.0;
			if (y <= hk.x)
				continue;
			vec3 Q = worldPos(perspToOrtho(pp, y), y);
			vec2 w = Q.xz + wo + vec2(0.0, float(L) * 37.0);
			vec2 cell = floor(w / 24.0);
			float h1 = hash3(vec3(cell, float(L)));
			if (h1 > u_Particles.x * 0.35)
				continue;
			float h2 = hash3(vec3(cell, float(L) + 11.0)), h3 = hash3(vec3(cell, float(L) + 23.0));
			vec2 mp = (cell + 0.5 + 0.3 * (vec2(h2, h3) - 0.5)) * 24.0 + 4.0 * vec2(sin(t * 0.37 + h2 * 6.28), sin(t * 0.29 + h3 * 6.28));
			vec2 dd = (w - mp) * vec2(1.0, 0.5); // on screen: depth counts half
			float a = 1.0 - smoothstep(0.25, 0.9, length(dd));
			if (a <= 0.0)
				continue;
			vec3 lq = vec3(0.0);
			for (int i = 0; i < min(u_LightCount, 8); i++) {
				vec3 V = worldPos(u_LightPos[i].xy, u_LightHeight[i].x) - Q;
				float x = dot(V, V) / (u_LightPos[i].z * u_LightPos[i].z);
				lq += u_LightColor[i].rgb * u_LightPos[i].w * max(1.0 - x, 0.0) / (1.0 + 4.0 * x);
			}
			pacc += a * (0.6 + 0.4 * sin(t * 2.3 + h1 * 40.0)) * lq * u_Particles.y;
			if (h1 < u_Particles.x * 0.35 * 0.25) // a quarter of them are fireflies, blinking slowly
				pacc += a * vec3(0.75, 1.0, 0.35) * (u_Particles.z * night * smoothstep(0.6, 1.0, sin(t * 0.8 + h2 * 30.0)) * 1.5);
		}
		color += pacc * (1.0 - emitter);
	}


	// Rim light: a thin bright edge where a character borders what's behind it, strongest along the top (light from
	// behind and above), colored by the lights around; lifts characters off the ground.
	if (u_Rim.x > 0.0 && abs(surface - 0.2) < 0.1) {
		float rim = 0.0;
		for (int k = 0; k < 8; k++) {
			vec2 dir = vec2(cos(float(k) * 0.785398), sin(float(k) * 0.785398));
			rim += abs(textureLod(u_EmissionTexture, tc + dir * u_Rim.y * px, 0.0).a - 0.2) > 0.1 ? 0.5 + 0.5 * max(dir.y, 0.0) : 0.0;
		}
		vec3 rl = light * (u_Lighting.x * 0.6) + vec3(0.3 + 0.3 * u_Sun.w) * amb_k;
		color += min(rim / 3.0, 1.0) * u_Rim.x * rl * (0.4 + albedo) * (1.0 - emitter);
	}

	// Distance haze: up the screen (further away) colors fade toward a pale, desaturated average of the surroundings,
	// as lit as the scene is: aerial perspective layers the depth.
	if (u_Haze.x > 0.0) {
		vec3 env = textureLod(u_AlbedoTexture, vec2(0.5, 0.75), u_GI.y + 4.0).rgb;
		vec3 hz = mix(vec3(dot(env, vec3(0.3, 0.59, 0.11))), env, 0.5) * 1.3 * amb_k * u_Tint.rgb;
		float farz = clamp(P.z / (2.0 * u_GameSize.y), 0.0, 1.0); // ground depth: 0 bottom of the screen, 1 top
		color = mix(color, hz, u_Haze.x * smoothstep(u_Haze.y, 1.0, farz) * (1.0 - 0.6 * emitter));
	}

	// Light bloom: glowing things (spells, fire, auras) bleed soft light around them. The emission buffer's mips from
	// 2 game px up, four diagonal taps each so the low mips don't show their blocks, wider mips weighted up.
	if (u_Bloom.x > 0.0) {
		vec3 b = vec3(0.0);
		vec2 es = 1.0 / vec2(textureSize(u_EmissionTexture, 0));
		for (int k = 0; k < 5; k++) {
			float lod = u_Bloom.w + 1.0 + u_Bloom.y + float(k);
			vec2 o = exp2(lod) * es * 0.5;
			b += (textureLod(u_EmissionTexture, v_TexCoord + o, lod).rgb + textureLod(u_EmissionTexture, v_TexCoord - o, lod).rgb +
				textureLod(u_EmissionTexture, v_TexCoord + vec2(o.x, -o.y), lod).rgb + textureLod(u_EmissionTexture, v_TexCoord + vec2(-o.x, o.y), lod).rgb) * (0.15 + 0.075 * float(k));
		}
		color += b * u_Bloom.x;
	}
	FragColor = vec4(color, 1.0);
}
#endif

#endif
