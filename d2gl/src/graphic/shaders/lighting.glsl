/*
	Emissive lighting pass: everything the game draws additively in the world (spells, fire, auras)
	was written to the emission buffer; its mip chain spreads that as soft colored light, which is
	applied to the unlit surface color so even dark areas pick up the light.
*/

#ifdef VERTEX

layout(location = 0) in vec2 Position;
layout(location = 1) in vec2 TexCoord;

uniform mat4 u_MVP;

out vec2 v_TexCoord;

void main()
{
	gl_Position = u_MVP * vec4(Position, 0.0, 1.0);
	v_TexCoord = TexCoord;
}

// =============================================================
#elif FRAGMENT

layout(location = 0) out vec4 FragColor;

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
uniform vec4 u_LightHeight[48];     // x: 3D light height above its ground point (game px), smoothed on the CPU
uniform vec4 u_Origin;              // xy: camera scroll (game px): noise anchored to the world, not the screen
uniform sampler2D u_ShadowTexture;  // rgba: occlusion of lights 0..3
uniform sampler2D u_ShadowTexture2; // rgba: occlusion of lights 4..7
uniform sampler2D u_ShadowTexture3; // rgba: occlusion of lights 8..11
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

in vec2 v_TexCoord;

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
	return C + (q - C) * u_PerspK.z;
}

vec2 perspToOrtho(vec2 s, float h)
{
	if (u_Persp.x <= 0.0)
		return s;
	vec2 C = vec2(u_Persp.y, u_Persp.w * 0.5);
	s = C + (s - C) / u_PerspK.z;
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
	vec2 s0 = C + (pp - C) / u_PerspK.z; // before zoom
	float Y = u_Persp.w - perspToOrtho(pp, 0.0).y;
	float k = tag > 0.75 ? u_PerspK.x : 0.35 * u_PerspK.y;
	vec2 lean = vec2(s0.x - u_Persp.y, s0.y - u_Persp.w - u_Persp.z); // y up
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
float occludedAt(vec3 Q, vec2 px)
{
	vec2 sp = orthoToPersp(vec2(Q.x, Q.y + Q.z * 0.5), Q.y); // where Q shows on screen
	vec2 uv = sp * px;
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
float traceShadow(vec3 P, vec3 L3, float jitter, vec2 px)
{
	vec3 D = L3 - P;
	float len = length(D);
	vec3 side = vec3(-D.z, 0.0, D.x);
	side = dot(side, side) > 1e-4 ? normalize(side) : vec3(1.0, 0.0, 0.0);
	float occ = 0.0;
	const int STEPS = 12;
	for (int k = 0; k < STEPS; k++) {
		float t = (float(k) + jitter) / float(STEPS);
		float u = mix(3.0 / len, 0.94, t * t); // denser near the receiver: crisp contact
		vec3 Q = P + D * u;
		vec3 w = side * (u_Depth2.x * u * (0.6 + 0.8 * jitter));
		float o = (occludedAt(Q, px) + occludedAt(Q + w, px) + occludedAt(Q - w, px)) / 3.0;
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

// Mist density at screen-space world point Q (worldPos of the current view) offset to the world by o.
float mistDensity(vec3 Q, vec3 o)
{
	float H = u_Fog.y, t = u_Fog.z;
	// mostly at the far edge (up the screen), some at the sides, little near the camera
	float zr = (Q.z - u_GameSize.y) / u_GameSize.y;
	float xr = (Q.x - 0.5 * u_GameSize.x) / (0.5 * u_GameSize.x);
	float r = length(vec2(xr * 0.75, zr > 0.0 ? zr : zr * 0.6));
	float mask = smoothstep(u_Fog.w, u_Fog.w + 0.45, r);
	if (mask <= 0.0)
		return 0.0;
	vec3 q = (Q + o) * vec3(1.0, 1.6, 1.0) / 80.0 + vec3(0.08, 0.015, 0.045) * t; // billows ~80 px, slow drift
	float n = 0.55 * vnoise(q) + 0.3 * vnoise(q * 2.03 + 7.1) + 0.15 * vnoise(q * 4.1 - 3.7 + vec3(0.0, 0.03 * t, 0.0));
	float bank = smoothstep(0.25, 0.65, vnoise(q * vec3(0.3, 0.0, 0.3) + 11.3)); // banks and clear stretches, not even dots
	float y = Q.y / H;
	// puffs with gaps between them; the tops erode into rounded billows
	return mask * bank * smoothstep(0.3, 0.68, n - 0.3 * y) * (1.0 - smoothstep(0.55, 1.0, y));
}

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
	bool obj_relief = relief > 0.0 && surface < 0.75;
	float bump_sum = 0.0, bump_w = 0.0;
	// Per-pixel noise for the shadow rays, anchored to the world: it scrolls with the ground instead of crawling over it.
	vec2 rs = vec2(textureSize(u_HeightTexture, 0)) * px; // render px per game px
	vec2 wq = floor(gl_FragCoord.xy - floor(u_Origin.xy * rs + 0.5));
	float jitter = fract(52.9829189 * fract(dot(wq, vec2(0.06711056, 0.00583715))));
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
	vec3 refl = vec3(0.0);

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
			if (u_Depth.y > 0.0 && i < int(u_Depth.w) && x < u_Depth2.y) // sticky shadow slots, faded in and out
				o = traceShadow(P, L3, jitter, px) * u_Depth.y * u_LightColor[i].w; // out to reach x radius: also dims the game's own light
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
	// wet ground: darker, but light pools keep more (sheen)
	vec3 color = (base * (1.0 - wet * u_Wet.y) + lit * (1.0 - wet * u_Wet.y * 0.5)) * (1.0 - ao);
	color += refl * wet * u_Wet.z * 1.5; // the water reflects the light itself, not the ground's color
	if (u_Depth.x > 0.0) // depth darkening: the far half of the screen fades toward black (lights keep some)
		color *= 1.0 - u_Depth2.z * smoothstep(0.0, 1.0, far) * (1.0 - 0.5 * emitter);

	// Ground mist: march the view ray from the top of the layer down to this pixel's surface. The ray stays on this
	// pixel, so a point at height y lies at worldPos(p, y): floors look through the whole layer, a character's legs
	// through part of it, anything above the layer through none. Lit by the nearby lights (they glow in it) over an
	// ambient taken from the surroundings and the darkness setting; brighter toward the tops.
	// Only the ground (not roofs, tagged 0.9) and things with a known height.
	if (u_Fog.x > 0.0 && hk.x < u_Fog.y && (surface > 0.95 || hk.y > 0.5)) {
		const int STEPS = 8;
		float H = u_Fog.y;
		float dy = (H - hk.x) / float(STEPS);
		float ds = dy * 2.236; // path length per step: the ray rises 1 per sqrt(5)
		vec3 o = vec3(-u_Origin.x, 0.0, -2.0 * u_Origin.y); // screen -> world anchored
		vec3 env = textureLod(u_AlbedoTexture, tc, u_GI.y + 1.0).rgb;
		vec3 amb = mix(vec3(dot(env, vec3(0.3, 0.59, 0.11))), env, 0.35) * 1.5 * (1.0 - min(d * 0.4, 0.85));
		vec3 glow = light * (u_Lighting.x * 0.45);
		float T = 1.0;
		vec3 acc = vec3(0.0);
		for (int k = 0; k < STEPS; k++) {
			float y = H - (float(k) + jitter) * dy;
			float sigma = 0.03 * u_Fog.x * mistDensity(worldPos(perspToOrtho(pp, y), y), o); // along the perspective ray
			if (sigma <= 0.0)
				continue;
			float a = 1.0 - exp(-sigma * ds);
			acc += T * a * (amb * (0.6 + 0.4 * y / H) + glow);
			T *= 1.0 - a;
		}
		float keep = 1.0 - emitter; // spells shine through
		color = mix(color, color * T + acc, keep);
	}
	FragColor = vec4(color, 1.0);
}

#endif
