/*
	Temporal anti-aliasing of the lit world (glide): every frame is rendered with a sub-pixel jitter and blended
	into a history buffer that follows the camera scroll. History is clipped to the current frame's local color
	range (YCoCg variance box), so anything that moved or changed is taken from the current frame instead of
	smearing.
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
layout(location = 1) out vec4 FragColor2; // DLSS guides pass: motion

uniform sampler2D u_Texture; // current frame (jittered)
uniform sampler2D u_History; // previous result, RGBA16F
uniform vec4 u_TAA;          // xy: uv the world moved since the last frame, z: weight of the current frame, w: 1 = history valid
uniform vec4 u_TAAMotion;    // xy: 1 / game size, zw: render size
in vec2 v_TexCoord;

uniform sampler2D u_Motion;  // xy: game px a unit's pixel moved since the last frame (y down), 0: static world
uniform sampler2D u_Height;  // x: height above the ground (game px)
uniform vec4 u_Persp;        // perspective camera: x distance D (game px, 0 off), y center x, z upward shift, w game height
uniform vec4 u_PerspK;       // x height nearness kh, y depth nearness ky, z zoom
uniform vec4 u_DOF;          // x max blur (game px), y in-focus depth (game px), z falloff (game px), w 1 = depth-of-field pass, 2 = DLSS guides

// see lighting.glsl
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

// Depth of field: blur radius (game px) from how far a pixel's ground row is from the player's, in the flat layout.
float dofCoC(vec2 uv)
{
	float h = textureLod(u_Height, uv, 0.0).x;
	vec2 gs = 1.0 / u_TAAMotion.xy;
	float d = perspToOrtho(uv * gs, h).y - h - gs.y * 0.5; // y up: > 0 farther than the player
	return u_DOF.x * smoothstep(u_DOF.y, u_DOF.y + u_DOF.z, d > 0.0 ? d : -1.25 * d);
}

// Where this pixel's content was last frame (uv): units by their own motion, the rest with the world scroll.
vec2 historyUV(vec2 uv)
{
	vec2 m = texture(u_Motion, uv).xy;
	vec2 shift = any(notEqual(m, vec2(0.0))) ? vec2(m.x, -m.y) : u_TAA.xy / u_TAAMotion.xy; // game px, y up
	if (u_Persp.x > 0.0) { // under perspective the move is made in the flat layout, then seen through the camera
		float h = texture(u_Height, uv).x;
		vec2 gs = 1.0 / u_TAAMotion.xy;
		return orthoToPersp(perspToOrtho(uv * gs, h) - shift, h) * u_TAAMotion.xy;
	}
	return uv - shift * u_TAAMotion.xy;
}

vec3 toYCoCg(vec3 c) { return vec3(dot(c, vec3(0.25, 0.5, 0.25)), dot(c, vec3(0.5, 0.0, -0.5)), dot(c, vec3(-0.25, 0.5, -0.25))); }
vec3 toRGB(vec3 c) { return vec3(c.x + c.y - c.z, c.x + c.z, c.x - c.y - c.z); }

void main()
{
	if (u_DOF.w > 1.5) { // DLSS guides, upright (top row first): depth 0 near .. 1 far, motion in render px to last frame (y down)
		vec2 uv = vec2(v_TexCoord.x, 1.0 - v_TexCoord.y);
		float h = texture(u_Height, uv).x;
		vec2 gs = 1.0 / u_TAAMotion.xy;
		float far = perspToOrtho(uv * gs, h).y - h - gs.y * 0.5; // flat layout, y up: > 0 farther than the player
		FragColor = vec4(clamp(0.5 + 0.4 * far / gs.y, 0.001, 0.999), 0.0, 0.0, 1.0);
		FragColor2 = vec4((historyUV(uv) - uv) * u_TAAMotion.zw * vec2(1.0, -1.0), 0.0, 1.0);
		return;
	}
	if (u_DOF.w > 0.5) { // second pass: u_History holds the resolved frame; gather taps whose own blur reaches here
		vec3 acc = texture(u_History, v_TexCoord).rgb;
		float r = dofCoC(v_TexCoord), wsum = 1.0;
		if (r > 0.3) {
			for (int i = 0; i < 20; i++) {
				float rr = sqrt((float(i) + 0.5) / 20.0) * r, a = float(i) * 2.3999632;
				vec2 uv = v_TexCoord + vec2(cos(a), sin(a)) * rr * u_TAAMotion.xy;
				float w = clamp(dofCoC(uv) - rr + 1.0, 0.0, 1.0); // sharp things don't bleed into the blur behind
				acc += texture(u_History, uv).rgb * w;
				wsum += w;
			}
		}
		FragColor = vec4(acc / wsum, 1.0);
		return;
	}
	vec2 ts = 1.0 / vec2(textureSize(u_Texture, 0));
	vec3 cur = toYCoCg(texture(u_Texture, v_TexCoord).rgb);
	vec3 m1 = vec3(0.0), m2 = vec3(0.0);
	for (int y = -1; y <= 1; y++)
		for (int x = -1; x <= 1; x++) {
			vec3 s = toYCoCg(texture(u_Texture, v_TexCoord + vec2(x, y) * ts).rgb);
			m1 += s;
			m2 += s * s;
		}
	m1 /= 9.0;
	vec3 sigma = sqrt(max(m2 / 9.0 - m1 * m1, 0.0));

	vec2 huv = historyUV(v_TexCoord);
	if (u_TAA.w < 0.5 || any(lessThan(huv, vec2(0.0))) || any(greaterThan(huv, vec2(1.0)))) {
		FragColor = vec4(toRGB(cur), 1.0);
		return;
	}
	vec3 hist = toYCoCg(texture(u_History, huv).rgb);

	// clip the history toward the box centre (keeps its hue, unlike a per-channel clamp)
	vec3 ext = 1.25 * sigma + 1.0 / 255.0;
	vec3 v = hist - m1;
	vec3 a = abs(v / ext);
	float mx = max(a.x, max(a.y, a.z));
	if (mx > 1.0)
		hist = m1 + v / mx;

	FragColor = vec4(toRGB(mix(hist, cur, u_TAA.z)), 1.0);
}

#endif
