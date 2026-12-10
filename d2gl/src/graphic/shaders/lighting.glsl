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
uniform vec4 u_GameSize;
uniform int u_LightCount;
uniform vec4 u_LightPos[48];   // xy: game px (y up), z: radius, w: strength
uniform vec4 u_LightColor[48];      // w: shadow fade of the first u_ShadowParams.x lights
uniform sampler2D u_ShadowTexture;  // rgba: occlusion of lights 0..3
uniform sampler2D u_ShadowTexture2; // rgba: occlusion of lights 4..7
uniform sampler2D u_ShadowTexture3; // rgba: occlusion of lights 8..11
uniform vec4 u_ShadowParams;        // x: shadowed light count, y: strength, z: reach (light radii), w: relief
uniform int u_BlobCount;
uniform float u_BlobStrength;
uniform vec4 u_Blobs[64];           // xy: foot (game px, y up), z: radius, w: weight

in vec2 v_TexCoord;

// Height for surface relief: brightness of the unlit surface. D2's tiles were rendered from lit 3D scenes, so
// brightness slopes follow the stones' real bumps closely enough. Neighbours that aren't floor or wall (a
// character standing there) count as flat so sprite outlines don't emboss the ground.
float reliefHeight(vec2 uv, float h0)
{
	if (texture(u_EmissionTexture, uv).a < 0.35)
		return h0;
	return dot(texture(u_AlbedoTexture, uv).rgb, vec3(0.3, 0.59, 0.11));
}

void main()
{
	vec3 scene = texture(u_SceneTexture, v_TexCoord).rgb;
	vec3 albedo = texture(u_AlbedoTexture, v_TexCoord).rgb;

	// Point lights: round, smooth falloff, flattened a bit vertically (isometric ground).
	vec2 p = v_TexCoord * u_GameSize.xy;

	// Shadow mask, lightly blurred (one game px), only on surfaces that receive shadows.
	float surface = texture(u_EmissionTexture, v_TexCoord).a; // 1 floor, 0.5 wall, 0.2 sprite, 0 glow
	float occ_w = surface > 0.35 ? surface : 0.0; // floors full, walls half (as before), sprites none
	vec4 occ = min(texture(u_ShadowTexture, v_TexCoord), 1.0) * occ_w;
	vec4 occ2 = min(texture(u_ShadowTexture2, v_TexCoord), 1.0) * occ_w;
	vec4 occ3 = min(texture(u_ShadowTexture3, v_TexCoord), 1.0) * occ_w;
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
					float s = texture(u_EmissionTexture, v_TexCoord + vec2(float(c) * blur, d) * px).a;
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
			hc = (h0 + reliefHeight(v_TexCoord + vec2(blur, 0.0) * px, h0) + reliefHeight(v_TexCoord - vec2(blur, 0.0) * px, h0) +
				reliefHeight(v_TexCoord + vec2(0.0, blur) * px, h0) + reliefHeight(v_TexCoord - vec2(0.0, blur) * px, h0)) / 5.0;
		float ring = 0.0;
		float r = max(u_AOParams.w, blur + 1.0);
		for (int k = 0; k < 8; k++) {
			vec2 o = vec2(cos(float(k) * 0.785398), sin(float(k) * 0.785398)) * r;
			ring += reliefHeight(v_TexCoord + o * px, h0);
		}
		float cavity = clamp((ring / 8.0 - hc) * 4.0, 0.0, 1.0);
		ao = 1.0 - (1.0 - ao * u_AOParams.x) * (1.0 - cavity * u_AOParams.z);
		ao *= u_Lighting.w;
	}

	// Surface normal from the brightness slope (floors and walls only).
	vec3 n = vec3(0.0, 0.0, 1.0);
	float relief = surface > 0.35 ? u_ShadowParams.w : 0.0;
	if (relief > 0.0) {
		// Slope over 1 and 2 px: the wider one calms the tiles' dithering into broader bumps.
		vec2 dx = vec2(px.x, 0.0), dy = vec2(0.0, px.y);
		float gx = reliefHeight(v_TexCoord + dx, h0) - reliefHeight(v_TexCoord - dx, h0) + 0.5 * (reliefHeight(v_TexCoord + 2.0 * dx, h0) - reliefHeight(v_TexCoord - 2.0 * dx, h0));
		float gy = reliefHeight(v_TexCoord + dy, h0) - reliefHeight(v_TexCoord - dy, h0) + 0.5 * (reliefHeight(v_TexCoord + 2.0 * dy, h0) - reliefHeight(v_TexCoord - 2.0 * dy, h0));
		n = normalize(vec3(-gx * relief, -gy * relief, 1.0)); // y up, like p and the light positions
	}

	vec3 sum = vec3(0.0);
	float blocked = 0.0; // how much of the nearby light is shadowed: also dims the game's own lighting there
	for (int i = 0; i < u_LightCount; i++) {
		vec2 d = (p - u_LightPos[i].xy) * vec2(1.0, 1.6);
		float x = dot(d, d) / (u_LightPos[i].z * u_LightPos[i].z);
		float a = max(1.0 - x, 0.0);
		float f = u_LightPos[i].w * a * a / (1.0 + 6.0 * x);
		float o = i < int(u_ShadowParams.x) ? (i < 4 ? occ[i] : (i < 8 ? occ2[i - 4] : occ3[i - 8])) * u_LightColor[i].w : 0.0;
		// Relief: slopes facing the light brighten, slopes facing away darken (flat ground unchanged).
		// Light ~48 game px up; screen y on the ground covers twice the distance (isometric).
		vec3 ld = normalize(vec3((u_LightPos[i].xy - p) * vec2(1.0, 2.0), 48.0));
		float shade = clamp(dot(n, ld) / (n.z * max(ld.z, 0.2)), 0.0, 2.5); // vs. flat ground: average brightness kept
		// Relief shadows: march the brightness height toward the light; bumps shadow the cracks behind them, long
		// when the light is low (far), none right under it. Height: up to 4 game px per relief unit.
		if (relief > 0.0 && f > 0.003) {
			vec2 toL = u_LightPos[i].xy - p;
			float dist = length(toL * vec2(1.0, 2.0));
			vec2 dir = toL / max(length(toL), 1e-3);
			float rise = 48.0 / max(dist, 1.0); // light height over ground distance, per px
			float H = 4.0 * relief, base_h = h0 * H, rs = 0.0;
			for (int k = 1; k <= 5; k++) {
				float s = float(k) * 1.25;
				float hs = reliefHeight(v_TexCoord + dir * s * px, h0) * H;
				rs = max(rs, clamp((hs - base_h - s * rise) * 0.6, 0.0, 1.0));
			}
			shade *= 1.0 - 0.85 * rs;
		}
		sum += u_LightColor[i].rgb * f * (1.0 - o) * shade;
		// Shadows read far beyond the bright pool (reach x radius): what they darken there is the game's own
		// lighting, which is what makes them visible and long like under a real lamp.
		blocked = max(blocked, min(u_LightPos[i].w, 1.0) * clamp(1.0 - x / (u_ShadowParams.z * u_ShadowParams.z), 0.0, 1.0) * o);
	}
	float m = max(sum.r, max(sum.g, sum.b));
	vec3 light = sum / (m + 1e-4) * (m * 2.0 / (m + 1.0)); // 1 torch -> 1.0, many sources cap at 2.0
	vec3 lit = albedo * light * (u_Lighting.x * 0.6);

	// Darken the game's own image (gamma curve keeps highlights) so added light has room;
	// emitters themselves stay bright.
	vec3 e0 = texture(u_EmissionTexture, v_TexCoord).rgb;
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
	FragColor = vec4((base + lit) * (1.0 - ao), 1.0);
}

#endif
