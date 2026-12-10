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
	static constexpr int SHADOW_MAX = 12; // lights casting shadows (one shadow mask channel each)

	struct Light {
		glm::vec2 pos;
		glm::vec3 color, t_color;
		float strength = 0.0f, t_strength = 0.0f;
		float radius = 0.0f, t_radius = 0.0f;
		float shadow = 0.0f; // shadow fade (0: no shadow slot)
	};

	GLuint pbo[2] = { 0, 0 };
	glm::ivec2 pbo_size[2] = {};
	glm::vec2 pbo_cell[2] = {};
	int frame = 0;
	std::vector<Light> lights;
	std::chrono::steady_clock::time_point last = std::chrono::steady_clock::now();

	glm::vec4 u_pos[MAX];   // xy pos, z radius, w strength
	glm::vec4 u_color[MAX];
	int count = 0;
	int shadowed = 0; // the first `shadowed` lights cast shadows; u_color.w is their fade

	// Call with the emission texture bound on the active unit (mips generated).
	void update(int level, glm::vec2 game_size, glm::vec2 shift, float smoothing, float radius_bias)
	{
		const auto now = std::chrono::steady_clock::now();
		const float dt = std::chrono::duration<float>(now - last).count();
		last = now;
		if (dt > 0.25f)
			lights.clear(); // menu, loading screen: nothing carries over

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
			l.t_strength = 0.0f; // lights not seen again fade out
		}

		// Last frame's readback: detect blobs.
		const glm::ivec2 sz = pbo_size[prev];
		if (frame > 0 && sz.x > 0) {
			glBindBuffer(GL_PIXEL_PACK_BUFFER, pbo[prev]);
			if (auto px = (const float*)glMapBufferRange(GL_PIXEL_PACK_BUFFER, 0, sz.x * sz.y * 16, GL_MAP_READ_BIT)) {
				detect(px, sz, pbo_cell[prev], shift, radius_bias);
				glUnmapBuffer(GL_PIXEL_PACK_BUFFER);
			}
		}
		glBindBuffer(GL_PIXEL_PACK_BUFFER, 0);
		frame++;

		// Unity-style lerp, frame-rate independent.
		const float a = 1.0f - powf(glm::clamp(smoothing, 0.0f, 0.99f), dt * 60.0f);
		for (auto& l : lights) {
			l.strength += (l.t_strength - l.strength) * a;
			l.radius += (l.t_radius - l.radius) * a;
			l.color += (l.t_color - l.color) * a;
		}
		lights.erase(std::remove_if(lights.begin(), lights.end(), [](const Light& l) { return l.t_strength == 0.0f && l.strength < 0.01f; }), lights.end());

		std::sort(lights.begin(), lights.end(), [](const Light& x, const Light& y) { return x.strength > y.strength; });
		if (lights.size() > MAX * 2)
			lights.resize(MAX * 2);

		// Shadow slots are sticky: a light keeps its shadow unless clearly outranked (flames of similar strength
		// flicker past each other every frame), and shadows fade in and out instead of popping.
		std::vector<int> rank(lights.size());
		for (size_t i = 0; i < rank.size(); i++)
			rank[i] = (int)i;
		std::stable_sort(rank.begin(), rank.end(), [&](int x, int y) {
			return lights[x].strength * (lights[x].shadow > 0.0f ? 1.5f : 1.0f) > lights[y].strength * (lights[y].shadow > 0.0f ? 1.5f : 1.0f);
		});
		std::vector<bool> want(lights.size(), false);
		for (size_t r = 0; r < rank.size() && r < (size_t)SHADOW_MAX; r++)
			want[rank[r]] = lights[rank[r]].strength > 0.05f;
		int holders = 0;
		for (auto& l : lights)
			holders += l.shadow > 0.0f;
		const float fade = dt / 0.3f;
		for (int r : rank) {
			auto& l = lights[r];
			if (l.shadow > 0.0f)
				l.shadow = glm::clamp(l.shadow + (want[r] ? fade : -fade), 0.0f, 1.0f);
			else if (want[r] && holders < SHADOW_MAX) {
				l.shadow = std::min(fade, 1.0f); // a slot freed up
				holders++;
			}
		}

		// Output: shadow holders first (the shadow masks follow light order), then the rest by strength.
		count = 0;
		for (int pass = 0; pass < 2; pass++) {
			for (auto& l : lights) {
				if ((l.shadow > 0.0f) != (pass == 0) || count == MAX)
					continue;
				u_pos[count] = { l.pos, l.radius, l.strength };
				u_color[count] = { l.color, pass == 0 ? l.shadow : 0.0f };
				count++;
			}
			if (pass == 0)
				shadowed = count;
		}
	}

private:
	struct Acc {
		float w = 0.0f;
		glm::vec2 p = {};
		glm::vec3 c = {};
	};

	std::vector<int> label;
	std::vector<int> stack;

	void detect(const float* px, glm::ivec2 sz, glm::vec2 cell, glm::vec2 shift, float radius_bias)
	{
		const float threshold = 0.03f;
		auto m_at = [&](int i) { return std::max(px[i * 4], std::max(px[i * 4 + 1], px[i * 4 + 2])); };

		label.assign(sz.x * sz.y, -1);
		std::vector<Acc> blobs;
		struct Group { int blob; int key; Acc acc; };
		std::vector<Group> groups;

		for (int start = 0; start < sz.x * sz.y; start++) {
			if (label[start] >= 0 || m_at(start) < threshold)
				continue;
			const int id = (int)blobs.size();
			blobs.push_back({});
			const size_t first_group = groups.size();
			label[start] = id;
			stack.assign(1, start);
			while (!stack.empty()) {
				const int i = stack.back();
				stack.pop_back();
				const int x = i % sz.x, y = i / sz.x;
				const float m = m_at(i);
				const glm::vec2 p = (glm::vec2(x, y) + 0.5f) * cell;
				const glm::vec3 c = { px[i * 4], px[i * 4 + 1], px[i * 4 + 2] };
				blobs[id].w += m;
				const int key = (y / GROUP) * 4096 + x / GROUP;
				auto g = std::find_if(groups.begin() + first_group, groups.end(), [&](const Group& gr) { return gr.key == key; });
				if (g == groups.end()) {
					groups.push_back({ id, key, {} });
					g = groups.end() - 1;
				}
				g->acc.w += m;
				g->acc.p += p * m;
				g->acc.c += c;
				for (int dy = -1; dy <= 1; dy++) {
					for (int dx = -1; dx <= 1; dx++) {
						const int nx = x + dx, ny = y + dy;
						if (nx < 0 || ny < 0 || nx >= sz.x || ny >= sz.y)
							continue;
						const int n = ny * sz.x + nx;
						if (label[n] < 0 && m_at(n) >= threshold) {
							label[n] = id;
							stack.push_back(n);
						}
					}
				}
			}
		}

		const float base_radius = 130.0f * exp2f(radius_bias);
		std::vector<bool> taken(lights.size(), false);
		for (auto& g : groups) {
			const float W = blobs[g.blob].w;
			const float total = std::min(W / 0.3f, 1.0f) * (1.0f + 0.12f * log2f(std::max(W, 1.0f))); // torch-sized flame = 1, huge spell ~2
			const float strength = total * g.acc.w / W;
			const float radius = base_radius * (1.0f + 0.1f * log2f(std::max(g.acc.w, 1.0f)));
			const glm::vec2 pos = g.acc.p / g.acc.w + shift;
			const float cm = std::max(g.acc.c.r, std::max(g.acc.c.g, g.acc.c.b));
			const glm::vec3 color = cm > 0.0f ? g.acc.c / cm : glm::vec3(1.0f);

			int best = -1;
			float best_d = 24.0f + radius * 0.3f;
			for (size_t i = 0; i < lights.size(); i++) {
				const float d = glm::length(lights[i].pos - pos);
				if (!taken[i] && d < best_d) {
					best_d = d;
					best = (int)i;
				}
			}
			if (best >= 0) {
				auto& l = lights[best];
				taken[best] = true;
				l.pos = glm::mix(l.pos, pos, 0.6f); // follows missiles, calms centroid jitter of animated flames
				l.t_strength = strength;
				l.t_radius = radius;
				l.t_color = color;
			} else {
				lights.push_back({ pos, color, color, strength * 0.5f, strength, radius, radius }); // spells show up fast
				taken.push_back(true);
			}
		}
	}
};

}
