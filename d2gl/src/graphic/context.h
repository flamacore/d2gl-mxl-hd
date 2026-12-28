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

#pragma once

#include "types.h"
#include "vertex.h"
#include "point_lights.h"
#include "modules/anim_interp.h"

#include "command_buffer.h"
#include "frame_buffer.h"
#include "object.h"
#include "pipeline.h"
#include "texture.h"
#include "uniform_buffer.h"

namespace d2gl {

#define MAX_FRAME_LATENCY 6
#define MAX_INDICES 6 * 50000
#define MAX_VERTICES 4 * 50000
#define MAX_VERTICES_MOD 4 * 20000
#define PIXEL_BUFFER_SIZE 12 * 1024 * 1024
#define MAX_FRAMETIME_SAMPLE_COUNT 120

#define TEXTURE_SLOT_DEFAULT 0
#define TEXTURE_SLOT_GAME 1
#define TEXTURE_SLOT_POSTFX1 2
#define TEXTURE_SLOT_POSTFX2 3
#define TEXTURE_SLOT_PREFX 4
#define TEXTURE_SLOT_BLOOM1 5
#define TEXTURE_SLOT_BLOOM2 6
#define TEXTURE_SLOT_HDTEXT 7
#define TEXTURE_SLOT_ALBEDO 8
#define TEXTURE_SLOT_EMISSION 9
#define TEXTURE_SLOT_SHADOW 16
#define TEXTURE_SLOT_SHADOW2 17
#define TEXTURE_SLOT_SHADOW3 18
#define TEXTURE_SLOT_HEIGHT 19
#define TEXTURE_SLOT_MOTION 20
#define TEXTURE_SLOT_TAA 21
#define TEXTURE_SLOT_TAA_OUT 22
#define TEXTURE_SLOT_RT 23 // and 24: ray-traced bounced light + AO, reflections (rt_bridge)
#define TEXTURE_SLOT_AIR 25 // light shafts, sun shadow
#define TEXTURE_SLOT_MIST 26

#define TEXTURE_SLOT_LUT 11
#define TEXTURE_SLOT_CURSOR 12
#define TEXTURE_SLOT_FONTS 13
#define TEXTURE_SLOT_MASK 14
#define TEXTURE_SLOT_MAP 15

#define IMAGE_UNIT_BLUR 0
#define IMAGE_UNIT_FXAA 1

#pragma warning(push)
#pragma warning(disable : 26495)
template <typename T, size_t t_size, size_t d_size>
struct Vertices {
	T* ptr = nullptr;
	uint32_t count = 0;
	uint32_t start = 0;
	std::array<T, t_size> data[d_size];
};
#pragma warning(pop)

struct VertexParams {
	uint32_t color = 0;
	uint8_t tex_shift = 0;
	glm::vec<2, uint16_t> tex_ids = { 0, 0 };
	glm::vec<2, uint16_t> offsets = { 0, 0 };
	glm::vec<4, uint8_t> flags = { 0, 0, 0, 0 };
};

struct SharpenData {
	float strength = 0.405f;
	float clamp = 0.135f;
	float radius = 1.0f;
};

struct FrameMetrics {
	double frame_time = 0.0;
	double prev_time = 0.0;
	std::deque<double> frame_times;
	double average_frame_time = 0.0;
	LARGE_INTEGER time = { 0 };
	double frequency = 0.0;

	uint32_t vertex_count = 0;
	uint32_t drawcall_count = 0;
	uint32_t frame_count = 0;
	uint32_t frame_sample_count = 0;
};

struct LimiterMetrics {
	bool active = false;
	HANDLE timer = 0;
	LARGE_INTEGER due_time = { 0 };
	float frame_len_ms = 0.0f;
	uint64_t frame_len_ns = 0;
};

struct GLCaps {
	bool compute_shader = false;
	bool independent_blending = false;
};

class Context {
	HGLRC m_context = nullptr;
	HANDLE m_semaphore_cpu[MAX_FRAME_LATENCY];
	HANDLE m_semaphore_gpu[MAX_FRAME_LATENCY];
	CommandBuffer m_command_buffer[MAX_FRAME_LATENCY];
	bool m_rendering = true;

	GLuint m_pixel_buffer;
	GLuint m_index_buffer;
	GLuint m_vertex_array;
	GLuint m_vertex_buffer;
	GLuint m_vertex_mod_buffer;
	uint32_t m_frame_index = 0;

	bool m_delay_push = false;
	bool m_ingame_push = false;
	uint32_t m_ingame_submitted = 0;
	Vertices<Vertex, MAX_VERTICES, MAX_FRAME_LATENCY> m_vertices;
	Vertices<VertexMod, MAX_VERTICES_MOD, MAX_FRAME_LATENCY> m_vertices_mod;
	Vertices<VertexMod, MAX_VERTICES_MOD, MAX_FRAME_LATENCY> m_vertices_ingame;
	Vertices<VertexMod, MAX_VERTICES_MOD, 1> m_vertices_late;
	VertexParams m_vertex_params;
	glm::vec4 m_sprite_filter_data = { -1.0f, -1.0f, -1.0f, -1.0f };
	glm::vec4 m_lighting_data = { -1.0f, -1.0f, -1.0f, -1.0f };
	uint32_t m_weather_vertices = 0; // rain drawn this frame
	float m_wetness = 0.0f;          // 0 dry .. 1 soaked
	int m_wet_level = -1;
	float m_outdoor = 0.0f;          // sun/moon: 0 inside .. 1 outdoors, faded
	glm::vec3 m_air_tint = glm::vec3(1.0f); // act air color, faded
	glm::vec2 m_player_foot = { 0.0f, 0.0f }; // player's foot point this frame (game px, y down)
	bool m_player_seen = false;
	size_t m_wall_vstart = SIZE_MAX; // first vertex of the wall tile being drawn (ground lines filled in by addWallSegment)
	std::chrono::steady_clock::time_point m_wet_time = std::chrono::steady_clock::now();

	FrameMetrics m_frame;
	LimiterMetrics m_limiter;

	std::unique_ptr<Texture> m_game_texture;
	std::unique_ptr<UniformBuffer> m_game_color_ubo;
	std::unique_ptr<Pipeline> m_game_pipeline;
	bool m_xbr = false; // the sprite filter m_game_pipeline was built with
	std::unique_ptr<FrameBuffer> m_game_framebuffer;
	std::unique_ptr<Pipeline> m_movie_pipeline;

	glm::vec3 m_sharpen_data;
	glm::uvec2 m_fxaa_work_size = { 0, 0 };
	std::unique_ptr<UniformBuffer> m_postfx_ubo;
	std::unique_ptr<Texture> m_postfx_texture;
	std::unique_ptr<FrameBuffer> m_postfx_framebuffer;
	std::unique_ptr<Pipeline> m_postfx_pipeline;
	std::unique_ptr<Pipeline> m_fxaa_compute_pipeline;

	std::unique_ptr<Pipeline> m_mod_pipeline;
	std::unique_ptr<Pipeline> m_hdtext_pipeline;
	int m_current_shader = -1;

	// Glide only
	std::unique_ptr<Texture> m_glide_texture;
	std::map<uint32_t, std::pair<uint32_t, BlendType>> m_blend_types;
	uint32_t m_current_blend_index = 0;
	bool m_blend_locked = false;

	glm::vec2 m_bloom_data;
	glm::uvec2 m_bloom_tex_size = { 0, 0 };
	glm::uvec2 m_bloom_work_size = { 0, 0 };
	std::unique_ptr<UniformBuffer> m_bloom_ubo;
	std::unique_ptr<Texture> m_bloom_texture;
	std::unique_ptr<FrameBuffer> m_bloom_framebuffer;
	std::unique_ptr<Pipeline> m_blur_compute_pipeline;

	std::unique_ptr<Texture> m_lut_texture;
	std::unique_ptr<Texture> m_prefx_texture;
	std::unique_ptr<Pipeline> m_prefx_pipeline;
	std::unique_ptr<Pipeline> m_lighting_pipeline;
	std::unique_ptr<Pipeline> m_taa_pipeline;
	std::unique_ptr<FrameBuffer> m_taa_framebuffer; // resolve target, RGBA16F
	std::unique_ptr<Texture> m_taa_history;         // last resolve, RGBA16F
	bool m_taa_valid = false;
	GLint m_jitter_loc = -2;
	GLint m_persp_loc = -2, m_perspk_loc = -2, m_player_loc = -2;
	void setJitter(glm::vec2 ndc);
	void setPersp(glm::vec4 p, glm::vec4 k, glm::vec4 player);
	PointLights m_point_lights;
	std::unique_ptr<FrameBuffer> m_shadow_framebuffer;
	std::unique_ptr<Pipeline> m_trace_pipeline; // lighting.glsl's trace pass
	glm::uvec2 m_shadow_size = { 0, 0 }; // effects resolution (App.fx_scale): 2D masks and traced shadows
	std::vector<Vertex> m_casters; // world sprites that cast shadows this frame (color2 = packed foot point)
	size_t m_wall_start = SIZE_MAX; // first caster of the wall tile being drawn

public:
	Context();
	~Context();

	static void renderThread(void* context);

	void onResize(glm::uvec2 w_size, glm::uvec2 g_size, uint32_t bpp = 8);
	void createGamePipeline();
	void createShadowBuffer(glm::uvec2 game_size); // at the effects resolution (App.fx_scale)
	void onShaderChange();
	void onStageChange();
	void setBlendState(uint32_t index);

	void beginFrame();
	void bindDefaultFrameBuffer();
	void presentFrame();

	inline uint32_t getFrameIndex() { return m_frame_index; }
	inline CommandBuffer* getCommandBuffer() { return &m_command_buffer[m_frame_index]; }

	void setViewport(glm::ivec2 size, glm::ivec2 offset = { 0, 0 });
	inline void bindFrameBuffer(const std::unique_ptr<FrameBuffer>& framebuffer, bool clear = true) { framebuffer->bind(clear); }
	inline void bindPipeline(const std::unique_ptr<Pipeline>& pipeline, uint32_t index = 0) { pipeline->bind(index); }

	void pushVertex(const GlideVertex* vertex, glm::vec2 fix = { 0.0f, 0.0f }, glm::ivec2 offset = { 0, 0 });
	void addWallSegment(int orientation, glm::vec2 origin, float width);
	void flushVertices();
	void drawQuad(int8_t flag_x = 0, int8_t flag_y = 0, int16_t tex_id = 0);

	inline void toggleDelayPush(bool delay) { m_delay_push = delay; }
	inline void toggleInGamePush(bool ingame) { m_ingame_push = ingame; }
	void pushObject(const std::unique_ptr<Object>& object);
	void appendDelayedObjects();
	void flushInGameHD(bool hd_layer = true);

	inline void setVertexColor(uint32_t color) { m_vertex_params.color = color; }
	inline void setVertexTexShift(uint8_t shift) { m_vertex_params.tex_shift = shift; }
	inline void setVertexTexNum(glm::vec<2, uint16_t> tex_ids) { m_vertex_params.tex_ids = tex_ids; }
	inline void setVertexOffset(glm::vec<2, uint16_t> offsets) { m_vertex_params.offsets = offsets; }
	inline void setVertexFlagX(uint8_t flag) { m_vertex_params.flags.x = flag; }
	inline void setVertexFlagY(uint8_t flag) { m_vertex_params.flags.y = flag; }
	inline void setVertexFlagZ(uint8_t flag) { m_vertex_params.flags.z = flag; }
	inline void setVertexFlagW(uint8_t flag) { m_vertex_params.flags.w = flag; }

	inline const double getFrameTime() { return m_frame.frame_time; }
	inline const double getAvgFrameTime() { return m_frame.average_frame_time; }
	inline const uint32_t getFrameCount() { return m_frame.frame_count; }
	inline const uint32_t getVertexCount() { return m_frame.vertex_count; }
	inline const uint32_t getDrawCallCount() { return m_frame.drawcall_count; }

	void toggleVsync();
	void setFpsLimit(bool active, int max_fps);
	void takeScreenShot();

	void imguiStartFrame();
	void imguiRender();

private:
	void resetFileTime();

	void imguiInit();
	void imguiDestroy();

public:
	static void APIENTRY debugMessageCallback(GLenum source, GLenum type, GLuint id, GLenum severity, GLsizei length, const GLchar* message, const void* data);

	inline static std::unique_ptr<Context> createContext() { return std::make_unique<Context>(); }
	inline static std::unique_ptr<Texture> createTexture(const TextureCreateInfo& info) { return std::make_unique<Texture>(info); }
	inline static std::unique_ptr<Pipeline> createPipeline(const PipelineCreateInfo& info) { return std::make_unique<Pipeline>(info); }
	inline static std::unique_ptr<FrameBuffer> createFrameBuffer(const FrameBufferCreateInfo& info) { return std::make_unique<FrameBuffer>(info); }
	inline static std::unique_ptr<UniformBuffer> createUniformBuffer(const UniformBufferCreateInfo& info) { return std::make_unique<UniformBuffer>(info); }
};

}