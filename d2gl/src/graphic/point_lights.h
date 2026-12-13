#pragma once

#include <algorithm>
#include <chrono>
#include <vector>

namespace d2gl {

// Turns the emission buffer into discrete point lights. A small mip (~8 game px per cell) is read back
// one frame late through a PBO, glowing cells are grouped into blobs, and each blob becomes a light whose
// strength and reach grow only with log2 of its size: a big spell lands at a few times a torch, not
// thousands. Lights are matched frame to frame and lerped, so flame flicker stays calm.
// Positions are game px with y up (texture space).
// ponytail: screen-space detection; light passes through walls and trails fast missiles by one frame.
struct PointLights {
	static constexpr int MAX = 48;
	static constexpr int GROUP = 8; // big blobs split into lights every GROUP cells (fire walls, bolts)

	struct Light {
		glm::vec2 pos;
		glm::vec3 color, t_color;
		float strength = 0.0f, t_strength = 0.0f;
		float radius = 0.0f, t_radius = 0.0f;
		float shadow = 0.0f;  // shadow fade (0: no shadow slot)
		float shaft = 0.0f;   // light shaft fade (0: no shaft slot)
		float height = -1.0f; // 3D: height above its ground point (game px), smoothed; < 0 until known
		float kept = 0.0f;    // last frame's target strength: lights at or past the screen edge keep shining
		float still = 0.0f;   // seconds seen standing still (torches, not missiles)
	};

	GLuint pbo[2] = { 0, 0 };
	glm::ivec2 pbo_size[2] = {};
	glm::vec2 pbo_cell[2] = {};
	int frame = 0;
	std::vector<Light> lights;
	std::chrono::steady_clock::time_point last = std::chrono::steady_clock::now();

	glm::vec4 u_pos[MAX];   // xy pos, z radius, w strength
	glm::vec4 u_color[MAX];
	glm::vec4 u_height[MAX]; // x: light height (3D), y: light shaft fade
	glm::vec2 origin = {};   // camera scroll so far (game px, wraps): world-anchored noise
	int count = 0;
	int shadowed = 0; // the first `shadowed` lights cast shadows; u_color.w is their fade
	static constexpr int SHAFTS = 4; // lights that get (sticky) light shaft slots

	// Call with the emission texture bound on the active unit (mips generated). height_of(pos): a light's height above
	// its ground point; shadow_max: lights that get (sticky) shadow slots.
	template <class H>
	void update(int level, glm::vec2 game_size, glm::vec2 shift, float smoothing, float radius_bias, int shadow_max, H&& height_of)
	{
		const auto now = std::chrono::steady_clock::now();
		const float dt = std::chrono::duration<float>(now - last).count();
		last = now;
		if (dt > 1.0f) { // menu, loading screen: nothing carries over (a hitch alone doesn't reset)
			lights.clear();
			origin = {};
		}
		origin = glm::mod(origin + shift, glm::vec2(4096.0f));
		const float keep = expf(-dt / 8.0f); // standing lights off screen fade over several seconds

		if (!pbo[0])
			glGenBuffers(2, pbo);

		// Queue this frame's readback.
		const int cur = frame & 1, prev = cur ^ 1;
		GLint w = 0, h = 0;
		glGetTexLevelParameteriv(GL_TEXTURE_2D, level, GL_TEXTURE_WIDTH, &w);
		glGetTexLevelParameteriv(GL_TEXTURE_2D, level, GL_TEXTURE_HEIGHT, &h);
		glBindBuffer(GL_PIXEL_PACK_BUFFER, pbo[cur]);
		if (pbo_size[cur] != glm::ivec2(w, h)) {
			glBufferData(GL_PIXEL_PACK_BUFFER, w * h * 16, nullptr, GL_STREAM_READ);
			pbo_size[cur] = { w, h };
		}
		pbo_cell[cur] = game_size / glm::vec2(w, h);
		glGetTexImage(GL_TEXTURE_2D, level, GL_RGBA, GL_FLOAT, nullptr);

		for (auto& l : lights) {
			l.pos += shift;
			l.kept = l.t_strength;
			l.t_strength = 0.0f; // lights not seen again fade out
		}

		// Last frame's readback: detect blobs.
		const glm::ivec2 sz = pbo_size[prev];
		if (frame > 0 && sz.x > 0) {
			glBindBuffer(GL_PIXEL_PACK_BUFFER, pbo[prev]);
			if (auto px = (const float*)glMapBufferRange(GL_PIXEL_PACK_BUFFER, 0, sz.x * sz.y * 16, GL_MAP_READ_BIT)) {
				detect(px, sz, pbo_cell[prev], shift, radius_bias, keep, dt);
				glUnmapBuffer(GL_PIXEL_PACK_BUFFER);
			}
		}
		glBindBuffer(GL_PIXEL_PACK_BUFFER, 0);
		frame++;

		// Not seen this frame but at or past the screen edge (scrolled off, or cut by it): a standing light (torch, not a
		// missile) keeps shining, slowly fading, until it is a radius off screen. On screen it fades out.
		for (auto& l : lights) {
			if (l.t_strength > 0.0f)
				continue;
			const float m = 12.0f;
			const float out = std::max(std::max(-l.pos.x, -l.pos.y), std::max(l.pos.x - game_size.x, l.pos.y - game_size.y));
			if (out > -m && out < l.radius && l.still > 0.5f)
				l.t_strength = l.kept * keep;
		}

		// Unity-style lerp, frame-rate independent. Rising 3x faster than falling: new lights and spells fade in
		// within a few frames instead of popping.
		const float sm = glm::clamp(smoothing, 0.0f, 0.99f);
		const float a = 1.0f - powf(sm, dt * 60.0f), a_up = 1.0f - powf(sm, dt * 180.0f);
		for (auto& l : lights) {
			l.strength += (l.t_strength - l.strength) * (l.t_strength > l.strength ? a_up : a);
			l.radius += (l.t_radius - l.radius) * a;
			l.color += (l.t_color - l.color) * a;
			const float th = height_of(l.pos);
			const float a_h = 1.0f - expf(-dt / (l.still > 0.5f ? 2.0f : 0.15f)); // standing lights hold their height: someone
			l.height = l.height < 0.0f ? th : l.height + (th - l.height) * a_h; // walking in front of a torch doesn't take it over
		}
		lights.erase(std::remove_if(lights.begin(), lights.end(), [](const Light& l) { return l.t_strength == 0.0f && l.strength < 0.01f; }), lights.end());

		std::sort(lights.begin(), lights.end(), [](const Light& x, const Light& y) { return x.strength > y.strength; });
		if (lights.size() > MAX * 2)
			lights.resize(MAX * 2);

		assign(&Light::shadow, glm::clamp(shadow_max, 0, MAX), dt);
		assign(&Light::shaft, SHAFTS, dt);

		// Output: shadow holders first (the shadow masks follow light order), then the rest by strength.
		count = 0;
		for (int pass = 0; pass < 2; pass++) {
			for (auto& l : lights) {
				if ((l.shadow > 0.0f) != (pass == 0) || count == MAX)
					continue;
				u_pos[count] = { l.pos, l.radius, l.strength };
				u_color[count] = { l.color, pass == 0 ? l.shadow : 0.0f };
				u_height[count] = { std::max(l.height, 0.0f), l.shaft, 0.0f, 0.0f };
				count++;
			}
			if (pass == 0)
				shadowed = count;
		}
	}

private:
	// Sticky slots (shadows, shafts): a light keeps its slot unless clearly outranked (flames of similar strength
	// flicker past each other every frame), and slots fade in and out instead of popping.
	void assign(float Light::*slot, int max_n, float dt)
	{
		std::vector<int> rank(lights.size());
		for (size_t i = 0; i < rank.size(); i++)
			rank[i] = (int)i;
		std::stable_sort(rank.begin(), rank.end(), [&](int x, int y) {
			return lights[x].strength * (lights[x].*slot > 0.0f ? 1.5f : 1.0f) > lights[y].strength * (lights[y].*slot > 0.0f ? 1.5f : 1.0f);
		});
		std::vector<bool> want(lights.size(), false);
		for (size_t r = 0; r < rank.size() && r < (size_t)max_n; r++)
			want[rank[r]] = lights[rank[r]].strength > 0.05f;
		int holders = 0;
		for (auto& l : lights)
			holders += l.*slot > 0.0f;
		const float fade = dt / 0.3f;
		for (int r : rank) {
			float& s = lights[r].*slot;
			if (s > 0.0f)
				s = glm::clamp(s + (want[r] ? fade : -fade), 0.0f, 1.0f);
			else if (want[r] && holders < max_n) {
				s = std::min(fade, 1.0f); // a slot freed up
				holders++;
			}
		}
	}

	struct Acc {
		float w = 0.0f;
		glm::vec2 p = {};
		glm::vec3 c = {};
	};

	std::vector<int> label;
	std::vector<int> stack;
	std::vector<int> cells;

	void detect(const float* px, glm::ivec2 sz, glm::vec2 cell, glm::vec2 shift, float radius_bias, float keep, float dt)
	{
		const float threshold = 0.03f;
		auto m_at = [&](int i) { return std::max(px[i * 4], std::max(px[i * 4 + 1], px[i * 4 + 2])); };
		const float base_radius = 130.0f * exp2f(radius_bias);

		struct Cand { glm::vec2 pos; glm::vec3 color; float strength, radius; bool edge; };
		std::vector<Cand> cands;
		struct Group { int key; Acc acc; };
		std::vector<Group> groups;
		label.assign(sz.x * sz.y, 0);

		for (int start = 0; start < sz.x * sz.y; start++) {
			if (label[start] || m_at(start) < threshold)
				continue;
			// Flood fill one blob.
			label[start] = 1;
			stack.assign(1, start);
			cells.clear();
			float W = 0.0f;
			glm::ivec2 lo = sz, hi = { -1, -1 };
			while (!stack.empty()) {
				const int i = stack.back();
				stack.pop_back();
				cells.push_back(i);
				const int x = i % sz.x, y = i / sz.x;
				W += m_at(i);
				lo = glm::min(lo, glm::ivec2(x, y));
				hi = glm::max(hi, glm::ivec2(x, y));
				for (int dy = -1; dy <= 1; dy++) {
					for (int dx = -1; dx <= 1; dx++) {
						const int nx = x + dx, ny = y + dy;
						if (nx < 0 || ny < 0 || nx >= sz.x || ny >= sz.y)
							continue;
						const int n = ny * sz.x + nx;
						if (!label[n] && m_at(n) >= threshold) {
							label[n] = 1;
							stack.push_back(n);
						}
					}
				}
			}
			// Small blobs are one light. Big ones (fire walls, bolts) split every GROUP cells on a grid fixed to the
			// blob, not the screen: scrolling doesn't split and merge a torch.
			const bool split = hi.x - lo.x >= GROUP || hi.y - lo.y >= GROUP;
			const bool edge = lo.x == 0 || lo.y == 0 || hi.x == sz.x - 1 || hi.y == sz.y - 1; // cut by the screen edge
			groups.clear();
			for (int i : cells) {
				const int x = i % sz.x, y = i / sz.x;
				const int key = split ? ((y - lo.y) / GROUP) * 4096 + (x - lo.x) / GROUP : 0;
				auto g = std::find_if(groups.begin(), groups.end(), [&](const Group& gr) { return gr.key == key; });
				if (g == groups.end()) {
					groups.push_back({ key, {} });
					g = groups.end() - 1;
				}
				const float m = m_at(i);
				g->acc.w += m;
				g->acc.p += (glm::vec2(x, y) + 0.5f) * cell * m;
				g->acc.c += glm::vec3(px[i * 4], px[i * 4 + 1], px[i * 4 + 2]);
			}
			const float total = std::min(W / 0.3f, 1.0f) * (1.0f + 0.12f * log2f(std::max(W, 1.0f))); // torch-sized flame = 1, huge spell ~2
			for (auto& g : groups) {
				const float cm = std::max(g.acc.c.r, std::max(g.acc.c.g, g.acc.c.b));
				cands.push_back({ g.acc.p / g.acc.w + shift, cm > 0.0f ? g.acc.c / cm : glm::vec3(1.0f), total * g.acc.w / W,
					base_radius * (1.0f + 0.1f * log2f(std::max(g.acc.w, 1.0f))), edge });
			}
		}

		// Strongest first: a spark that breaks off a flame must not claim the flame's light (and drag it off).
		std::stable_sort(cands.begin(), cands.end(), [](const Cand& x, const Cand& y) { return x.strength > y.strength; });
		std::vector<bool> taken(lights.size(), false);
		for (auto& c : cands) {
			int best = -1;
			float best_d = 24.0f + c.radius * 0.3f;
			for (size_t i = 0; i < lights.size(); i++) {
				const float d = glm::length(lights[i].pos - c.pos);
				if (!taken[i] && d < best_d) {
					best_d = d;
					best = (int)i;
				}
			}
			if (best >= 0) {
				auto& l = lights[best];
				taken[best] = true;
				if (c.edge) // cut by the edge: its centroid and size lie; keep tracking it with the camera
					l.t_strength = std::max(c.strength, l.kept * keep);
				else {
					l.still = glm::length(c.pos - l.pos) < 4.0f ? l.still + dt : 0.0f;
					l.pos = glm::mix(l.pos, c.pos, 0.6f); // follows missiles, calms centroid jitter of animated flames
					l.t_strength = c.strength;
				}
				l.t_radius = c.radius;
				l.t_color = c.color;
			} else {
				lights.push_back({ c.pos, c.color, c.color, 0.0f, c.strength, c.radius, c.radius }); // fades in
				taken.push_back(true);
			}
		}
	}
};

}
