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
uniform vec4 u_Lighting; // x: intensity, y: radius, z: darkness
uniform vec4 u_GameSize;
uniform int u_LightCount;
uniform vec4 u_LightPos[48];   // xy: game px (y up), z: radius, w: strength
uniform vec4 u_LightColor[48];
uniform sampler2D u_ShadowTexture;  // rgba: occlusion of lights 0..3
uniform sampler2D u_ShadowTexture2; // rgba: occlusion of lights 4..7
uniform vec4 u_ShadowParams;        // x: shadowed light count, y: strength, z: reach (light radii)
uniform int u_BlobCount;
uniform float u_BlobStrength;
uniform vec4 u_Blobs[64];           // xy: foot (game px, y up), z: radius, w: weight

in vec2 v_TexCoord;

void main()
{
	vec3 scene = texture(u_SceneTexture, v_TexCoord).rgb;
	vec3 albedo = texture(u_AlbedoTexture, v_TexCoord).rgb;

	// Point lights: round, smooth falloff, flattened a bit vertically (isometric ground).
	vec2 p = v_TexCoord * u_GameSize.xy;

	// Shadow mask, lightly blurred (one game px), only on surfaces that receive shadows.
	float receiver = texture(u_EmissionTexture, v_TexCoord).a;
	vec4 occ = min(texture(u_ShadowTexture, v_TexCoord), 1.0) * receiver;
	vec4 occ2 = min(texture(u_ShadowTexture2, v_TexCoord), 1.0) * receiver;

	vec3 sum = vec3(0.0);
	float blocked = 0.0; // how much of the nearby light is shadowed: also dims the game's own lighting there
	for (int i = 0; i < u_LightCount; i++) {
		vec2 d = (p - u_LightPos[i].xy) * vec2(1.0, 1.6);
		float x = dot(d, d) / (u_LightPos[i].z * u_LightPos[i].z);
		float a = max(1.0 - x, 0.0);
		float f = u_LightPos[i].w * a * a / (1.0 + 6.0 * x);
		float o = i < int(u_ShadowParams.x) ? (i < 4 ? occ[i] : occ2[i - 4]) : 0.0;
		sum += u_LightColor[i].rgb * f * (1.0 - o);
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
	float emitter = clamp(max(e0.r, max(e0.g, e0.b)) * 2.0, 0.0, 1.0);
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
	FragColor = vec4(base + lit, 1.0);
}

#endif
