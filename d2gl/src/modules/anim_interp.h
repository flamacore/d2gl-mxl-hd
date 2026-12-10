#pragma once

#include <chrono>
#include <cstring>
#include <array>
#include <unordered_map>
#include <vector>

// Sprite animation interpolation. D2 animations step at the game's tick rate; between frame changes each unit
// layer (body part, weapon...) blends from its previous frame into the current one. Layers are keyed by unit and
// cell file; when a layer's frame number changes, the pixels captured for its old frame go into a history slot in
// the glide texture array (extra layers past the atlas) and the shader blends them in over the frame interval.
// Main thread only. ponytail: one frame of latency (we blend toward the frame already shown); layers drawn from
// more than one texture (sprites > 256 px) aren't interpolated; the blend is clipped to the current frame's quad.
namespace d2gl {

struct AnimInterp {
	static constexpr int SLOTS = 256;          // 256x256 each, 4 per extra layer
	static constexpr int FIRST_LAYER = 512;    // glide texture layers 512..575
	static constexpr int FLOW_LAYER = FIRST_LAYER + SLOTS / 4; // motion grids: 64x32 bytes each, 128 per layer
	static constexpr int LAYERS = SLOTS / 4 + SLOTS / 128;
	static constexpr int GRID = 32; // motion cells per axis (8x8 texels each)
	using FlowGrid = std::array<uint8_t, GRID * 2 * GRID>; // per cell: dx, dy as 128 + 4 * px

	struct Frame {
		std::vector<uint8_t> pixels; // glide texture (index colors), padded to 256x256 on upload
		uint16_t w = 0, h = 0;
		glm::vec2 quad_min = { 1e9f, 1e9f };  // screen min of the quad, relative to the draw anchor
		glm::vec2 texel_min = { 0.0f, 0.0f }; // texel at that corner
		bool valid = false;
	};

	struct Layer {
		uint32_t frame = 0xFFFFFFFF;
		Frame cur, prev;
		int slot = -1;
		int textures = 0;   // textures bound while drawing this layer this time
		bool multi = false; // ever drawn from several textures: never interpolated
		double change_time = 0.0, interval = 0.04, last_seen = 0.0;
		uint64_t flow_key = 0; // frame pair whose motion grid is in this layer's slot
	};

	struct VertexParams {
		bool active = false;
		float slot1 = 0.0f, t = 0.0f; // slot + 1 (0: off), blend progress
		glm::vec2 prev_origin = { 0.0f, 0.0f }; // screen position of the previous frame's texel (0, 0)
	};

	std::unordered_map<uint64_t, Layer> layers;
	Layer* cur = nullptr;    // layer being drawn
	glm::vec2 anchor = { 0.0f, 0.0f };
	VertexParams vp;
	uint64_t slot_owner[SLOTS] = {};
	double slot_seen[SLOTS] = {};
	const void* last_unit = nullptr;
	uint32_t last_frame_count = 0;
	int ordinal = 0; // layer draw order within the unit (DCC composites share one cell file)
	double last_cleanup = 0.0;
	uint8_t upload_buf[256 * 256];
	int pending_upload = -1; // slot whose pixels are in upload_buf, for the caller to queue
	uint8_t lum[256] = {};   // palette brightness, for motion matching
	std::unordered_map<uint64_t, FlowGrid> flow_cache; // animations loop: each frame pair is matched once
	FlowGrid flow_out;
	int pending_flow = -1;   // slot whose grid is in flow_out

	static AnimInterp& Instance()
	{
		static AnimInterp instance;
		return instance;
	}

	static double now()
	{
		using namespace std::chrono;
		return duration<double>(steady_clock::now().time_since_epoch()).count();
	}

	// A unit layer starts drawing at anchor (raw game px, the space D2 emits its vertices in).
	void begin(const void* unit, const void* cell_file, uint32_t frame, glm::vec2 draw_anchor, uint32_t frame_count)
	{
		pending_upload = -1;
		const double t_now = now();
		if (unit != last_unit || frame_count != last_frame_count)
			ordinal = 0;
		last_unit = unit;
		last_frame_count = frame_count;
		const uint64_t key = (((uint64_t)(uintptr_t)unit << 32) ^ (uint64_t)(uintptr_t)cell_file) + ((uint64_t)ordinal++ << 56);
		Layer& l = layers[key];
		l.last_seen = t_now;
		if (l.frame != frame) {
			const bool was_seen = l.frame != 0xFFFFFFFF;
			l.prev.valid = false;
			if (was_seen && l.cur.valid && !l.multi) {
				std::swap(l.prev, l.cur);
				if (l.slot < 0 || slot_owner[l.slot] != key) {
					int best = 0; // least recently seen slot
					for (int i = 1; i < SLOTS; i++)
						if (slot_seen[i] < slot_seen[best])
							best = i;
					l.slot = best;
					slot_owner[l.slot] = key;
				}
				std::memset(upload_buf, 0, sizeof(upload_buf));
				for (int y = 0; y < l.prev.h && y < 256; y++)
					std::memcpy(upload_buf + y * 256, l.prev.pixels.data() + y * l.prev.w, std::min<int>(l.prev.w, 256));
				pending_upload = l.slot;
				l.interval = glm::clamp(t_now - l.change_time, 0.02, 0.25);
			}
			l.change_time = t_now;
			l.flow_key = 0;
			l.frame = frame;
			l.cur.valid = false;
		}
		l.textures = 0;
		l.cur.quad_min = { 1e9f, 1e9f };
		pending_flow = -1;
		cur = &l;
		anchor = draw_anchor;

		if (l.slot >= 0 && slot_owner[l.slot] == key)
			slot_seen[l.slot] = t_now;
		vp.active = l.prev.valid && l.slot >= 0 && slot_owner[l.slot] == key && !l.multi;
		if (vp.active) {
			vp.slot1 = (float)(l.slot + 1);
			vp.t = (float)glm::clamp((t_now - l.change_time) / l.interval, 0.0, 1.0);
			vp.prev_origin = anchor + l.prev.quad_min - l.prev.texel_min;
			if (vp.t >= 1.0f)
				vp.active = false;
		}

		if (t_now - last_cleanup > 2.0) {
			for (auto it = layers.begin(); it != layers.end();)
				it = (t_now - it->second.last_seen > 2.0 && &it->second != cur) ? layers.erase(it) : std::next(it);
			last_cleanup = t_now;
		}
	}

	// A texture is bound while drawing the current layer: keep its pixels for the next frame change.
	void texture(const uint8_t* data, uint32_t w, uint32_t h)
	{
		if (!cur)
			return;
		if (++cur->textures > 1) {
			cur->multi = true;
			return;
		}
		// Wildly different texture sizes: not the same layer moving (direction change, layer reorder).
		if (vp.active && (w * 2 < cur->prev.w || w > cur->prev.w * 2u || h * 2 < cur->prev.h || h > cur->prev.h * 2u))
			vp.active = false;
		cur->cur.pixels.assign(data, data + w * h);
		cur->cur.w = (uint16_t)w;
		cur->cur.h = (uint16_t)h;
	}

	// A vertex of the current layer: track the quad's corner and texel.
	void vertex(glm::vec2 p, glm::vec2 texel)
	{
		if (!cur)
			return;
		if (p.x < cur->cur.quad_min.x) {
			cur->cur.quad_min.x = p.x;
			cur->cur.texel_min.x = texel.x;
		}
		if (p.y < cur->cur.quad_min.y) {
			cur->cur.quad_min.y = p.y;
			cur->cur.texel_min.y = texel.y;
		}
	}

	static uint64_t hashBytes(const std::vector<uint8_t>& v)
	{
		uint64_t h = 1469598103934665603ull;
		for (uint8_t b : v)
			h = (h ^ b) * 1099511628211ull;
		return h;
	}

	// Motion of the previous frame's 8x8 blocks into the current frame (texel units, previous texel q lands on
	// current texel q - delta + motion). Coarse search on every other texel, then refined; empty blocks take
	// their neighbours' motion so pixels around the silhouette move too.
	void computeFlow(const Frame& a, const Frame& b, glm::ivec2 delta, FlowGrid& out)
	{
		const int gw = std::min((a.w + 7) / 8, GRID), gh = std::min((a.h + 7) / 8, GRID);
		glm::ivec2 mv[GRID][GRID];
		bool ok[GRID][GRID] = {};
		const auto pa = [&](int x, int y) -> int { return (x < 0 || y < 0 || x >= a.w || y >= a.h) ? -1 : (a.pixels[y * a.w + x] ? lum[a.pixels[y * a.w + x]] : -1); };
		const auto pb = [&](int x, int y) -> int { return (x < 0 || y < 0 || x >= b.w || y >= b.h) ? -1 : (b.pixels[y * b.w + x] ? lum[b.pixels[y * b.w + x]] : -1); };
		const auto cost = [&](int bx, int by, glm::ivec2 d, int step) {
			int c = 2 * (std::abs(d.x) + std::abs(d.y)) * step * step;
			for (int y = 0; y < 8; y += step)
				for (int x = 0; x < 8; x += step) {
					const int qx = bx * 8 + x, qy = by * 8 + y;
					const int va = pa(qx, qy), vb = pb(qx - delta.x + d.x, qy - delta.y + d.y);
					c += (va < 0 || vb < 0) ? ((va < 0) == (vb < 0) ? 0 : 80) : std::abs(va - vb);
				}
			return c;
		};
		for (int by = 0; by < gh; by++)
			for (int bx = 0; bx < gw; bx++) {
				int opaque = 0;
				for (int y = 0; y < 8; y++)
					for (int x = 0; x < 8; x++)
						opaque += pa(bx * 8 + x, by * 8 + y) >= 0;
				mv[by][bx] = { 0, 0 };
				if (opaque < 6)
					continue;
				glm::ivec2 best = { 0, 0 };
				int best_c = cost(bx, by, best, 2);
				for (int dy = -12; dy <= 12; dy += 2)
					for (int dx = -12; dx <= 12; dx += 2) {
						const int c = cost(bx, by, { dx, dy }, 2);
						if (c < best_c) {
							best_c = c;
							best = { dx, dy };
						}
					}
				glm::ivec2 fine = best;
				int fine_c = cost(bx, by, best, 1);
				for (int dy = -1; dy <= 1; dy++)
					for (int dx = -1; dx <= 1; dx++) {
						const int c = cost(bx, by, best + glm::ivec2(dx, dy), 1);
						if (c < fine_c) {
							fine_c = c;
							fine = best + glm::ivec2(dx, dy);
						}
					}
				mv[by][bx] = fine;
				ok[by][bx] = true;
			}
		for (int it = 0; it < 4; it++) { // fill empty cells from their neighbours
			bool next[GRID][GRID];
			std::memcpy(next, ok, sizeof(ok));
			for (int by = 0; by < gh; by++)
				for (int bx = 0; bx < gw; bx++) {
					if (ok[by][bx])
						continue;
					glm::ivec2 sum = { 0, 0 };
					int n = 0;
					const int nx[4] = { -1, 1, 0, 0 }, ny[4] = { 0, 0, -1, 1 };
					for (int k = 0; k < 4; k++) {
						const int x = bx + nx[k], y = by + ny[k];
						if (x >= 0 && y >= 0 && x < gw && y < gh && ok[y][x]) {
							sum += mv[y][x];
							n++;
						}
					}
					if (n) {
						mv[by][bx] = sum / n;
						next[by][bx] = true;
					}
				}
			std::memcpy(ok, next, sizeof(ok));
		}
		out.fill(128);
		for (int by = 0; by < gh; by++)
			for (int bx = 0; bx < gw; bx++) {
				out[by * GRID * 2 + bx * 2 + 0] = (uint8_t)glm::clamp(128 + mv[by][bx].x * 4, 0, 255);
				out[by * GRID * 2 + bx * 2 + 1] = (uint8_t)glm::clamp(128 + mv[by][bx].y * 4, 0, 255);
			}
	}

	void end()
	{
		if (!cur)
			return;
		if (cur->textures == 1 && cur->cur.quad_min.x < 1e8f) {
			// Fresh frame change: match the previous frame against this one (cached per pair) for the warp.
			if (vp.active && cur->slot >= 0 && cur->prev.valid) {
				const glm::ivec2 delta = glm::ivec2(glm::round(cur->cur.quad_min - cur->cur.texel_min - vp.prev_origin));
				const uint64_t key = hashBytes(cur->prev.pixels) * 31 + hashBytes(cur->cur.pixels) * 7 + (uint64_t)((delta.x + 512) * 1024 + delta.y + 512);
				if (cur->flow_key != key) {
					auto it = flow_cache.find(key);
					if (it == flow_cache.end()) {
						if (flow_cache.size() > 20000)
							flow_cache.clear();
						cur->cur.w && cur->prev.w ? computeFlow(cur->prev, cur->cur, delta, flow_out) : flow_out.fill(128);
						flow_cache[key] = flow_out;
					} else
						flow_out = it->second;
					cur->flow_key = key;
					pending_flow = cur->slot;
				}
			}
			cur->cur.quad_min -= anchor;
			cur->cur.valid = true;
		} else if (cur->textures > 1)
			cur->multi = true;
		cur = nullptr;
		vp.active = false;
	}
};

}
