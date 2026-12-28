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

#include "pch.h"
#include "context.h"
#include "rt_bridge.h"
#include "d2/common.h"
#include "helpers.h"
#include "modules/hd_cursor.h"
#include "modules/hd_text.h"
#include "modules/mini_map.h"
#include "modules/motion_prediction.h"
#include "option/menu.h"
#include "upscaler.h"
#include "win32.h"

#include <imgui/imgui.h>
#include <imgui/imgui_impl_opengl3.h>
#include <imgui/imgui_impl_win32.h>

namespace d2gl {

// Size of the effects buffers: App.fx_scale % of the render size, never under half the game size.
static glm::uvec2 fxSize(glm::uvec2 game_size)
{
	return glm::uvec2(glm::vec2(game_size) * std::max(0.5f, RENDERSCALE() * App.fx_scale.value / 100.0f));
}


bool automapenabled;

static bool useHDTextLayer()
{
	return ISGLIDE3X() && App.hd_text.active && !App.hd_text.apply_filters;
}
Context::Context()
{
	PIXELFORMATDESCRIPTOR pfd;
	memset(&pfd, 0, sizeof(PIXELFORMATDESCRIPTOR));
	pfd.nSize = sizeof(PIXELFORMATDESCRIPTOR);
	pfd.nVersion = 1;
	pfd.dwFlags = PFD_DRAW_TO_WINDOW | PFD_DOUBLEBUFFER | PFD_SUPPORT_OPENGL | PFD_GENERIC_ACCELERATED;
	pfd.iPixelType = PFD_TYPE_RGBA;
	pfd.cColorBits = 32;
	pfd.cDepthBits = 24;
	pfd.cStencilBits = 8;
	pfd.iLayerType = PFD_MAIN_PLANE;

	SetPixelFormat(App.hdc, ChoosePixelFormat(App.hdc, &pfd), &pfd);

	HGLRC context = wglCreateContext(App.hdc);
	wglMakeCurrent(App.hdc, context);

	if (glewInit() != GLEW_OK) {
		MessageBoxA(NULL, "OpenGL loader failed!", "OpenGL failed!", MB_OK);
		exit(1);
	}

	wglMakeCurrent(NULL, NULL);
	wglDeleteContext(context);

	std::vector<glm::vec<2, uint8_t>> versions = { { 4, 6 }, { 4, 5 }, { 4, 4 }, { 4, 3 }, { 4, 2 }, { 4, 1 }, { 4, 0 }, { 3, 3 } };
	for (auto& version : versions) {
		if (App.gl_ver.x < version.x)
			continue;
		if (App.gl_ver.y < version.y)
			continue;

		int attribs[] = {
			WGL_CONTEXT_MAJOR_VERSION_ARB, version.x,
			WGL_CONTEXT_MINOR_VERSION_ARB, version.y,
			WGL_CONTEXT_FLAGS_ARB, WGL_CONTEXT_FORWARD_COMPATIBLE_BIT_ARB,
			WGL_CONTEXT_PROFILE_MASK_ARB, WGL_CONTEXT_CORE_PROFILE_BIT_ARB, 0
		};
		if (App.debug)
			attribs[5] |= WGL_CONTEXT_DEBUG_BIT_ARB;

		if (m_context = wglCreateContextAttribsARB(App.hdc, 0, attribs)) {
			App.gl_ver = version;
			break;
		}
	}

	if (!m_context) {
		MessageBoxA(App.hwnd, "Requires OpenGL 3.3 or newer!", "Unsupported OpenGL version!", MB_OK | MB_ICONERROR);
		error_log("Requires OpenGL 3.3 or newer! exiting.");
		exit(1);
	}

	wglMakeCurrent(App.hdc, m_context);
	glewInit();

	GLint major_version, minor_version;
	glGetIntegerv(GL_MAJOR_VERSION, &major_version);
	glGetIntegerv(GL_MINOR_VERSION, &minor_version);

	char version_str[50] = { 0 };
	sprintf_s(version_str, "%d.%d", major_version, minor_version);
	trace_log("OpenGL: %s (%s | %s)", version_str, glGetString(GL_RENDERER), glGetString(GL_VENDOR));
	trace_log("OpenGL: Shading Language: %s", version_str, glGetString(GL_SHADING_LANGUAGE_VERSION));
	App.gl_ver_str = version_str;

	GLint max_texture_unit;
	glGetIntegerv(GL_MAX_TEXTURE_IMAGE_UNITS, &max_texture_unit);
	trace_log("OpenGL: GL_MAX_TEXTURE_IMAGE_UNITS = %d", max_texture_unit);

	if ((App.debug || App.log) && glewIsSupported("GL_KHR_debug")) {
		glEnable(GL_DEBUG_OUTPUT);
		glEnable(GL_DEBUG_OUTPUT_SYNCHRONOUS);
		glDebugMessageCallback(Context::debugMessageCallback, nullptr);
		glDebugMessageControl(GL_DONT_CARE, GL_DONT_CARE, GL_DONT_CARE, 0, nullptr, GL_TRUE);
		trace_log("OpenGL: GL_KHR_debug enabled!");
	}

	if (App.use_compute_shader && (glewIsSupported("GL_VERSION_4_3") || glewIsSupported("GL_ARB_compute_shader"))) {
		App.gl_caps.compute_shader = true;
		trace_log("OpenGL: Compute shader available.");
	}

	if (glewIsSupported("GL_VERSION_4_0")) {
		App.gl_caps.independent_blending = true;
		trace_log("OpenGL: Independent blending available.");
	}

	glDisable(GL_CULL_FACE);
	glDisable(GL_DEPTH_TEST);
	glDisable(GL_STENCIL_TEST);

	glEnable(GL_BLEND);
	glBlendEquation(GL_FUNC_ADD);

	uint32_t offset = 0;
	uint32_t* indices = new uint32_t[MAX_INDICES];
	for (size_t i = 0; i < MAX_INDICES; i += 6) {
		indices[i + 0] = offset + 0;
		indices[i + 1] = offset + 1;
		indices[i + 2] = offset + 2;
		indices[i + 3] = offset + 2;
		indices[i + 4] = offset + 3;
		indices[i + 5] = offset + 0;
		offset += 4;
	}

	glGenVertexArrays(1, &m_vertex_array);
	glBindVertexArray(m_vertex_array);

	glGenBuffers(1, &m_index_buffer);
	glBindBuffer(GL_ELEMENT_ARRAY_BUFFER, m_index_buffer);
	glBufferData(GL_ELEMENT_ARRAY_BUFFER, sizeof(indices[0]) * MAX_INDICES, indices, GL_STATIC_DRAW);
	delete[] indices;

	glGenBuffers(1, &m_vertex_buffer);
	glBindBuffer(GL_ARRAY_BUFFER, m_vertex_buffer);
	glBufferData(GL_ARRAY_BUFFER, sizeof(m_vertices.data[0]), NULL, GL_DYNAMIC_DRAW);

	glGenBuffers(1, &m_vertex_mod_buffer);
	glBindBuffer(GL_ARRAY_BUFFER, m_vertex_mod_buffer);
	glBufferData(GL_ARRAY_BUFFER, sizeof(m_vertices_ingame.data[0]), NULL, GL_DYNAMIC_DRAW);
	glBindBuffer(GL_ARRAY_BUFFER, 0);

	glGenBuffers(1, &m_pixel_buffer);
	glBindBuffer(GL_PIXEL_UNPACK_BUFFER, m_pixel_buffer);
	glBufferData(GL_PIXEL_UNPACK_BUFFER, PIXEL_BUFFER_SIZE, NULL, GL_DYNAMIC_DRAW);
	glBindBuffer(GL_PIXEL_UNPACK_BUFFER, 0);

	imguiInit();

	PipelineCreateInfo movie_pipeline_ci = { "movie" };
	movie_pipeline_ci.shader = g_shader_movie;
	movie_pipeline_ci.bindings = { { BindingType::Texture, "u_Texture", TEXTURE_SLOT_DEFAULT, &m_game_texture } };
	m_movie_pipeline = Context::createPipeline(movie_pipeline_ci);

	UniformBufferCreateInfo postfx_ubo_ci;
	postfx_ubo_ci.variables = { { "sharpen", sizeof(glm::vec4) }, { "rel_size", sizeof(glm::vec2) } };
	m_postfx_ubo = Context::createUniformBuffer(postfx_ubo_ci);

	m_sharpen_data = { App.sharpen.strength.value, App.sharpen.clamp.value, App.sharpen.radius.value };
	m_postfx_ubo->updateDataVec4f("sharpen", glm::vec4(m_sharpen_data, 1.0f));

	PipelineCreateInfo postfx_pipeline_ci = { "postfx" };
	postfx_pipeline_ci.shader = g_shader_postfx;
	postfx_pipeline_ci.bindings = {
		{ BindingType::UniformBuffer, "ubo_Metrics", m_postfx_ubo->getBinding() },
		{ BindingType::FBTexture, "u_Texture0", TEXTURE_SLOT_POSTFX1, &m_postfx_framebuffer },
		{ BindingType::Texture, "u_Texture1", TEXTURE_SLOT_POSTFX2, &m_postfx_texture },
	};
	m_postfx_pipeline = Context::createPipeline(postfx_pipeline_ci);
	m_postfx_pipeline->setUniformMat4f("u_MVP", glm::ortho(-1.0f, 1.0f, -1.0f, 1.0f));

	if (App.gl_caps.compute_shader) {
		PipelineCreateInfo fxaa_pipeline_ci = { "compute fxaa" };
		fxaa_pipeline_ci.shader = g_shader_postfx;
		fxaa_pipeline_ci.version = { 4, 3 };
		fxaa_pipeline_ci.bindings = {
			{ BindingType::Texture, "u_InTexture", TEXTURE_SLOT_POSTFX2, &m_postfx_texture },
			{ BindingType::Image, "u_OutTexture", IMAGE_UNIT_FXAA },
		};
		fxaa_pipeline_ci.compute = true;
		m_fxaa_compute_pipeline = Context::createPipeline(fxaa_pipeline_ci);
	}

	PipelineCreateInfo mod_pipeline_ci = { "module" };
	mod_pipeline_ci.shader = g_shader_mod;
	mod_pipeline_ci.attachment_blends = { { BlendType::SAlpha_OneMinusSAlpha } };
	mod_pipeline_ci.bindings = {
		{ BindingType::Texture, "u_CursorTexture", TEXTURE_SLOT_CURSOR },
		{ BindingType::Texture, "u_FontTexture", TEXTURE_SLOT_FONTS },
	};
	if (ISGLIDE3X()) {
		mod_pipeline_ci.bindings.push_back({ BindingType::FBTexture, "u_MapTexture", TEXTURE_SLOT_MAP, &m_game_framebuffer, 1 });
		mod_pipeline_ci.bindings.push_back({ BindingType::FBTexture, "u_MaskTexture", TEXTURE_SLOT_MASK, &m_game_framebuffer, 2 });
	}
	m_mod_pipeline = Context::createPipeline(mod_pipeline_ci);
	m_mod_pipeline->setUniform1i("u_IsGlide", ISGLIDE3X());
	if (ISGLIDE3X())
		m_mod_pipeline->setUniform1i("u_HDTextTexture", TEXTURE_SLOT_HDTEXT);

	if (ISGLIDE3X()) {
		TextureCreateInfo glide_texture_ci;
		glide_texture_ci.size = { 512, 512 };
		glide_texture_ci.layer_count = AnimInterp::FIRST_LAYER + AnimInterp::LAYERS; // atlas + animation history
		glide_texture_ci.format = { GL_R8, GL_RED };
		m_glide_texture = std::make_unique<Texture>(glide_texture_ci);

		TextureCreateInfo movie_texture_ci;
		movie_texture_ci.size = { 640, 480 };
		movie_texture_ci.filter = { GL_LINEAR, GL_LINEAR };
		movie_texture_ci.format = { GL_RGBA8, GL_BGRA };
		m_game_texture = Context::createTexture(movie_texture_ci);

		UniformBufferCreateInfo game_ubo_ci;
		game_ubo_ci.variables = { { "palette", 256 * sizeof(glm::vec4) }, { "gamma", 256 * sizeof(glm::vec4) } };
		m_game_color_ubo = Context::createUniformBuffer(game_ubo_ci);

		createGamePipeline();

		PipelineCreateInfo hdtext_pipeline_ci = { "hdtext" };
		hdtext_pipeline_ci.shader = g_shader_hdtext;
		hdtext_pipeline_ci.attachment_blends = { { BlendType::SAlpha_OneMinusSAlpha } };
		hdtext_pipeline_ci.bindings = {
			{ BindingType::FBTexture, "u_Texture", TEXTURE_SLOT_HDTEXT, &m_game_framebuffer, 3 },
		};
		m_hdtext_pipeline = Context::createPipeline(hdtext_pipeline_ci);
		m_hdtext_pipeline->setUniformMat4f("u_MVP", glm::ortho(-1.0f, 1.0f, -1.0f, 1.0f));

		TextureCreateInfo lut_texture_ci;
		lut_texture_ci.size = { 1024, 32 };
		lut_texture_ci.layer_count = 14;
		lut_texture_ci.slot = TEXTURE_SLOT_LUT;
		m_lut_texture = Context::createTexture(lut_texture_ci);

		auto image_data = helpers::loadImage("assets\\textures\\lut.png", false);
		m_lut_texture->fillImage(image_data, 1, 14);
		helpers::clearImage(image_data);

		if (App.gl_caps.compute_shader) {
			PipelineCreateInfo blur_pipeline_ci = { "compute blur" };
			blur_pipeline_ci.shader = g_shader_prefx;
			blur_pipeline_ci.version = { 4, 3 };
			blur_pipeline_ci.bindings = {
				{ BindingType::Texture, "u_InTexture", TEXTURE_SLOT_BLOOM2, &m_bloom_texture },
				{ BindingType::Image, "u_OutTexture", IMAGE_UNIT_BLUR },
			};
			blur_pipeline_ci.compute = true;
			m_blur_compute_pipeline = Context::createPipeline(blur_pipeline_ci);
		}

		UniformBufferCreateInfo bloom_ubo_ci;
		bloom_ubo_ci.variables = { { "bloom", sizeof(glm::vec2) }, { "rel_size", sizeof(glm::vec2) } };
		m_bloom_ubo = Context::createUniformBuffer(bloom_ubo_ci);

		m_bloom_data = { App.bloom.exposure.value, App.bloom.gamma.value };
		m_bloom_ubo->updateDataVec2f("bloom", m_bloom_data);

		PipelineCreateInfo prefx_pipeline_ci = { "prefx" };
		prefx_pipeline_ci.shader = g_shader_prefx;
		prefx_pipeline_ci.bindings = {
			{ BindingType::UniformBuffer, "ubo_Metrics", m_bloom_ubo->getBinding() },
			{ BindingType::Texture, "u_Texture", TEXTURE_SLOT_PREFX, &m_prefx_texture },
			{ BindingType::FBTexture, "u_BloomTexture1", TEXTURE_SLOT_BLOOM1, &m_bloom_framebuffer },
			{ BindingType::Texture, "u_BloomTexture2", TEXTURE_SLOT_BLOOM2, &m_bloom_texture },
			{ BindingType::Texture, "u_LUTTexture", m_lut_texture->getSlot(), &m_lut_texture },
		};
		m_prefx_pipeline = Context::createPipeline(prefx_pipeline_ci);
		m_prefx_pipeline->setUniformMat4f("u_MVP", glm::ortho(-1.0f, 1.0f, -1.0f, 1.0f));

		PipelineCreateInfo lighting_pipeline_ci = { "lighting" };
		lighting_pipeline_ci.shader = g_shader_lighting;
		lighting_pipeline_ci.attachment_blends = { { BlendType::NoBlend } };
		lighting_pipeline_ci.bindings = {
			{ BindingType::Texture, "u_SceneTexture", TEXTURE_SLOT_PREFX, &m_prefx_texture },
			{ BindingType::FBTexture, "u_AlbedoTexture", TEXTURE_SLOT_ALBEDO, &m_game_framebuffer, 4 },
			{ BindingType::FBTexture, "u_EmissionTexture", TEXTURE_SLOT_EMISSION, &m_game_framebuffer, 5 },
			{ BindingType::FBTexture, "u_HeightTexture", TEXTURE_SLOT_HEIGHT, &m_game_framebuffer, 6 },
			{ BindingType::FBTexture, "u_ShadowTexture", TEXTURE_SLOT_SHADOW, &m_shadow_framebuffer, 0 },
			{ BindingType::FBTexture, "u_ShadowTexture2", TEXTURE_SLOT_SHADOW2, &m_shadow_framebuffer, 1 },
			{ BindingType::FBTexture, "u_ShadowTexture3", TEXTURE_SLOT_SHADOW3, &m_shadow_framebuffer, 2 },
			{ BindingType::FBTexture, "u_AirTexture", TEXTURE_SLOT_AIR, &m_shadow_framebuffer, 3 },
			{ BindingType::FBTexture, "u_MistTexture", TEXTURE_SLOT_MIST, &m_shadow_framebuffer, 4 },
		};
		m_lighting_pipeline = Context::createPipeline(lighting_pipeline_ci);
		m_lighting_pipeline->setUniformMat4f("u_MVP", glm::ortho(-1.0f, 1.0f, -1.0f, 1.0f));
		m_lighting_pipeline->setUniform1i("u_RTGI", TEXTURE_SLOT_RT); // bound by rtbridge::rayTrace
		m_lighting_pipeline->setUniform1i("u_RTRefl", TEXTURE_SLOT_RT + 1);
		const std::string trace_source = std::string("#define TRACE 1\n") + g_shader_lighting;
		lighting_pipeline_ci.shader = trace_source.c_str();
		m_trace_pipeline = Context::createPipeline(lighting_pipeline_ci);
		m_trace_pipeline->setUniformMat4f("u_MVP", glm::ortho(-1.0f, 1.0f, -1.0f, 1.0f));

		PipelineCreateInfo taa_pipeline_ci = { "taa" };
		taa_pipeline_ci.shader = g_shader_taa;
		taa_pipeline_ci.attachment_blends = { { BlendType::NoBlend } };
		taa_pipeline_ci.bindings = {
			{ BindingType::Texture, "u_Texture", TEXTURE_SLOT_PREFX, &m_prefx_texture },
			{ BindingType::Texture, "u_History", TEXTURE_SLOT_TAA, &m_taa_history },
			{ BindingType::FBTexture, "u_Motion", TEXTURE_SLOT_MOTION, &m_game_framebuffer, 7 },
			{ BindingType::FBTexture, "u_Height", TEXTURE_SLOT_HEIGHT, &m_game_framebuffer, 6 },
		};
		m_taa_pipeline = Context::createPipeline(taa_pipeline_ci);
		m_taa_pipeline->setUniformMat4f("u_MVP", glm::ortho(-1.0f, 1.0f, -1.0f, 1.0f));
	} else {
		UniformBufferCreateInfo ubo_ci;
		ubo_ci.variables = { { "palette", 256 * sizeof(glm::vec4) } };
		m_game_color_ubo = Context::createUniformBuffer(ubo_ci);

		PipelineCreateInfo game_pipeline_ci = { "ddraw" };
		game_pipeline_ci.shader = g_shader_ddraw;
		game_pipeline_ci.bindings = {
			{ BindingType::UniformBuffer, "ubo_Colors", m_game_color_ubo->getBinding() },
			{ BindingType::Texture, "u_Texture", TEXTURE_SLOT_DEFAULT, &m_game_texture },
		};
		m_game_pipeline = Context::createPipeline(game_pipeline_ci);
		m_game_pipeline->setUniformMat4f("u_MVP", glm::ortho(-1.0f, 1.0f, 1.0f, -1.0f));
	}

	onResize(App.window.size, App.game.size);

	LARGE_INTEGER qpf;
	QueryPerformanceFrequency(&qpf);
	m_frame.frequency = double(qpf.QuadPart) / 1000.0;
	m_frame.frame_times.assign(MAX_FRAMETIME_SAMPLE_COUNT, m_frame.frame_time);

	m_limiter.timer = CreateWaitableTimer(NULL, TRUE, NULL);
	setFpsLimit(!App.vsync && App.foreground_fps.active, App.foreground_fps.range.value);

	m_vertices_mod.count = 0;
	m_vertices_mod.ptr = m_vertices_mod.data[m_frame_index].data();

	m_frame.vertex_count = 0;
	m_frame.drawcall_count = 0;

	for (uint32_t i = 0; i < MAX_FRAME_LATENCY; i++) {
		m_semaphore_cpu[i] = CreateSemaphore(NULL, 0, 1, NULL);
		m_semaphore_gpu[i] = CreateSemaphore(NULL, 0, 1, NULL);
		ReleaseSemaphore(m_semaphore_gpu[i], 1, NULL);
	}

	modules::HDText::Instance();
	modules::HDCursor::Instance();

	wglMakeCurrent(NULL, NULL);
	CreateThread(NULL, 0, (LPTHREAD_START_ROUTINE)Context::renderThread, reinterpret_cast<void*>(this), 0, NULL);
}

Context::~Context()
{
	m_rendering = false;
	for (uint32_t i = 0; i < MAX_FRAME_LATENCY; i++)
		ReleaseSemaphore(m_semaphore_cpu[i], 1, NULL);

	for (uint32_t i = 0; i < MAX_FRAME_LATENCY; i++)
		WaitForSingleObject(m_semaphore_gpu[i], INFINITE);

	wglMakeCurrent(App.hdc, m_context);
	imguiDestroy();

	glDeleteBuffers(1, &m_pixel_buffer);
	glDeleteBuffers(1, &m_vertex_buffer);
	glDeleteBuffers(1, &m_vertex_mod_buffer);
	glDeleteBuffers(1, &m_index_buffer);
	glDeleteVertexArrays(1, &m_vertex_array);

	wglMakeCurrent(NULL, NULL);
	wglDeleteContext(m_context);
}

void Context::renderThread(void* context)
{
	Context* ctx = reinterpret_cast<Context*>(context);
	wglMakeCurrent(App.hdc, ctx->m_context);
	uint32_t frame_index = 0;

	glBindBuffer(GL_ARRAY_BUFFER, ctx->m_vertex_buffer);
	Vertex::enableAttribArray();

	while (ctx->m_rendering) {
		WaitForSingleObject(ctx->m_semaphore_cpu[frame_index], INFINITE);
		const auto cmd = &ctx->m_command_buffer[frame_index];

		if (cmd->m_resized)
			ctx->onResize(cmd->m_window_size, cmd->m_game_size, cmd->m_game_tex_bpp);

		if (ctx->m_current_shader != App.shader.selected)
			ctx->onShaderChange();

		glBindBuffer(GL_ARRAY_BUFFER, ctx->m_vertex_buffer);
		if (cmd->m_vertex_count)
			glBufferSubData(GL_ARRAY_BUFFER, 0, cmd->m_vertex_count * sizeof(Vertex), ctx->m_vertices.data[frame_index].data());

		if (cmd->m_vertex_mod_ingame_count) {
			glBindBuffer(GL_ARRAY_BUFFER, ctx->m_vertex_mod_buffer);
			glBufferSubData(GL_ARRAY_BUFFER, 0, cmd->m_vertex_mod_ingame_count * sizeof(VertexMod), ctx->m_vertices_ingame.data[frame_index].data());
			glBindBuffer(GL_ARRAY_BUFFER, ctx->m_vertex_buffer);
		}

		if (cmd->m_tex_update_queue.count) {
			glBindBuffer(GL_PIXEL_UNPACK_BUFFER, ctx->m_pixel_buffer);
			glBufferSubData(GL_PIXEL_UNPACK_BUFFER, 0, cmd->m_tex_update_queue.data_offset, cmd->m_tex_buffer);
			for (uint32_t i = 0; i < cmd->m_tex_update_queue.count; i++) {
				const auto data = &cmd->m_tex_update_queue.tex_data[i];
				ctx->m_glide_texture->fill((uint8_t*)data->offset, data->tex_size.x, data->tex_size.y, data->tex_offset.x, data->tex_offset.y, data->tex_num);
			}
			glBindBuffer(GL_PIXEL_UNPACK_BUFFER, 0);
		}

		if (cmd->m_tex_update.bit && ctx->m_game_texture) {
			glBindBuffer(GL_PIXEL_UNPACK_BUFFER, ctx->m_pixel_buffer);
			glBufferSubData(GL_PIXEL_UNPACK_BUFFER, 0, cmd->m_tex_update.size.x * cmd->m_tex_update.size.y * cmd->m_tex_update.bit, cmd->m_tex_buffer);
			ctx->m_game_texture->fill(0, cmd->m_tex_update.size.x, cmd->m_tex_update.size.y);
			glBindBuffer(GL_PIXEL_UNPACK_BUFFER, 0);
		}

		Vertex::bindingDescription();
		if (ISGLIDE3X()) {
			if (ctx->m_xbr == App.sprite_filter.steer) { // the other filter was picked in the menu
				ctx->createGamePipeline();
				ctx->m_game_pipeline->setUniformMat4f("u_MVP", glm::ortho(0.0f, (float)cmd->m_game_size.x, (float)cmd->m_game_size.y, 0.0f));
			}
			const auto sf = glm::vec4(App.sprite_filter.active ? App.sprite_filter.strength.value : 0.0f, 1.0f / (2.0f * App.sprite_filter.sigma.value * App.sprite_filter.sigma.value),
				App.lighting.active ? App.lighting.effects.value : 1.0f, 0.0f);
			if (ctx->m_sprite_filter_data != sf) {
				ctx->m_game_pipeline->setUniformVec4f("u_SpriteFilter", sf);
				ctx->m_sprite_filter_data = sf;
			}
		}
		const glm::ivec2 vp_size = { App.viewport.stretched.x ? App.window.size.x : App.viewport.size.x, App.viewport.stretched.y ? App.window.size.y : App.viewport.size.y };
		const glm::ivec2 vp_offset = { App.viewport.stretched.x ? 0 : App.viewport.offset.x, App.viewport.stretched.y ? 0 : App.viewport.offset.y };

		// TAA: the world of this frame is drawn shifted by a sub-pixel Halton (2, 3) offset, 8 per cycle
		static uint32_t frame_no = 0, taa_frame = 0;
		static glm::vec2 jitter_px = { 0.0f, 0.0f }; // render px the world moved this frame (DLSS)
		frame_no++;
		bool taa_now = false;
		for (uint32_t i = 0; i < cmd->m_count; i++)
			taa_now |= cmd->m_commands[i].type == CommandType::TAA;
		{ // Camera life: the image keeps last frame's place when the world scrolls, then eases back (the view trails the
			// player); fights (spells near the player) zoom in a little. Teleports and big jumps reset it.
			static auto t0 = std::chrono::steady_clock::now();
			const auto now = std::chrono::steady_clock::now();
			const float dt = std::min(std::chrono::duration<float>(now - t0).count(), 0.1f);
			t0 = now;
			auto& cl = App.cam_life;
			const glm::vec2 sh = cmd->m_light_shift.z > 0.0f ? glm::vec2(cmd->m_light_shift.x, cmd->m_light_shift.y) : glm::vec2(0.0f);
			if (!cl.active || !App.persp.active || glm::length(sh) > 64.0f)
				cl.offset = glm::vec2(0.0f);
			else {
				cl.offset = (cl.offset - sh) * expf(-dt * 3.0f);
				if (const float l = glm::length(cl.offset); l > cl.lag.value)
					cl.offset *= cl.lag.value / l;
			}
			const float zt = cl.active ? 1.0f + cl.fight * cl.fight_zoom.value : 1.0f;
			cl.zoom += (zt - cl.zoom) * std::min(dt / (zt > cl.zoom ? 1.0f : 3.0f), 1.0f);
		}
		if (ISGLIDE3X()) {
			auto halton = [](uint32_t i, uint32_t b) { float f = 1.0f, r = 0.0f; for (; i; i /= b) { f /= (float)b; r += f * (float)(i % b); } return r; };
			const uint32_t k = frame_no % 8 + 1;
			const glm::vec2 rs = glm::vec2(cmd->m_game_size * RENDERSCALE());
			jitter_px = taa_now ? glm::vec2(halton(k, 2) - 0.5f, halton(k, 3) - 0.5f) : glm::vec2(0.0f);
			ctx->setJitter(jitter_px * 2.0f / rs);
			const glm::vec2 gs = glm::vec2(cmd->m_game_size);
			const PerspCam cam = perspCamera(gs);
			ctx->setPersp(cam.p, cam.k, cmd->m_player.z > 0.0f ? glm::vec4(cmd->m_player.x, cmd->m_player.y, 1.0f, 0.0f) : glm::vec4(0.0f));
		}

		for (uint32_t i = 0; i < cmd->m_count; i++) {
			const auto command = &cmd->m_commands[i];

			switch (command->type) {
				case CommandType::UBOUpdate: {
					const auto data = &cmd->m_ubo_update_queue.data[command->index];
					ctx->m_game_color_ubo->updateData(data->type == UBOType::Gamma ? "gamma" : "palette", data->value);
				} break;
				case CommandType::SetBlendState:
					ctx->bindPipeline(ctx->m_game_pipeline, command->index);
					break;
				case CommandType::DrawIndexed:
					if (command->draw.count > 0)
						glDrawElementsBaseVertex(GL_TRIANGLES, command->draw.count, GL_UNSIGNED_INT, 0, command->draw.start);
					break;
				case CommandType::DrawModInGame:
					if (command->draw.count > 0) {
						const bool hd_layer = useHDTextLayer() && command->index == 3;
						if (hd_layer)
							FrameBuffer::setDrawBuffer(3);
						else
							FrameBuffer::setDrawBuffers(1);
						ctx->bindPipeline(ctx->m_mod_pipeline);
						if (hd_layer) {
							ctx->m_game_framebuffer->getTexture(3)->unbind();
							ctx->m_mod_pipeline->setUniformVec2f("u_Scale", { 1.0f, 1.0f });
							ctx->m_mod_pipeline->setUniform1i("u_GameResPass", 1);
						}
						glBindBuffer(GL_ARRAY_BUFFER, ctx->m_vertex_mod_buffer);
						VertexMod::bindingDescription();
						glDrawElementsBaseVertex(GL_TRIANGLES, command->draw.count, GL_UNSIGNED_INT, 0, command->draw.start);
						if (hd_layer) {
							ctx->m_mod_pipeline->setUniform1i("u_GameResPass", 0);
							ctx->m_mod_pipeline->setUniformVec2f("u_Scale", App.viewport.scale);
						}
						glBindBuffer(GL_ARRAY_BUFFER, ctx->m_vertex_buffer);
						Vertex::bindingDescription();
						if (ctx->m_game_framebuffer)
							FrameBuffer::setDrawBuffers(ctx->m_game_framebuffer->getAttachmentCount());
					}
					break;
				case CommandType::PreFx:
					ctx->m_prefx_texture->fillFromBuffer(ctx->m_game_framebuffer);
					ctx->bindPipeline(ctx->m_prefx_pipeline);

					if (App.bloom.active) {
						ctx->bindFrameBuffer(ctx->m_bloom_framebuffer, false);
						ctx->setViewport(ctx->m_bloom_tex_size);
						ctx->drawQuad();

						if (App.gl_caps.compute_shader) {
							ctx->m_bloom_texture->fillFromBuffer(ctx->m_bloom_framebuffer);
							ctx->m_blur_compute_pipeline->dispatchCompute(0, ctx->m_bloom_work_size, GL_PIXEL_BUFFER_BARRIER_BIT);
							ctx->m_bloom_texture->fillFromBuffer(ctx->m_bloom_framebuffer);
							ctx->m_blur_compute_pipeline->dispatchCompute(1, ctx->m_bloom_work_size, GL_PIXEL_BUFFER_BARRIER_BIT);
							ctx->m_bloom_texture->fillFromBuffer(ctx->m_bloom_framebuffer);
							ctx->m_blur_compute_pipeline->dispatchCompute(0, ctx->m_bloom_work_size, GL_PIXEL_BUFFER_BARRIER_BIT);
							ctx->m_bloom_texture->fillFromBuffer(ctx->m_bloom_framebuffer);
							ctx->m_blur_compute_pipeline->dispatchCompute(1, ctx->m_bloom_work_size, GL_SHADER_IMAGE_ACCESS_BARRIER_BIT);
						} else {
							ctx->m_bloom_texture->fillFromBuffer(ctx->m_bloom_framebuffer);
							ctx->drawQuad(1);
							ctx->m_bloom_texture->fillFromBuffer(ctx->m_bloom_framebuffer);
							ctx->drawQuad(2);
							ctx->m_bloom_texture->fillFromBuffer(ctx->m_bloom_framebuffer);
							ctx->drawQuad(1);
							ctx->m_bloom_texture->fillFromBuffer(ctx->m_bloom_framebuffer);
							ctx->drawQuad(2);
						}

						ctx->bindFrameBuffer(ctx->m_game_framebuffer, false);
						ctx->setViewport(cmd->m_game_size * RENDERSCALE());
						ctx->bindPipeline(ctx->m_prefx_pipeline);
					}
					FrameBuffer::setDrawBuffers(1);
					ctx->drawQuad(3 + App.bloom.active, 0, App.lut.selected);

					ctx->bindPipeline(ctx->m_game_pipeline, command->index);
					FrameBuffer::setDrawBuffers(ctx->m_game_framebuffer->getAttachmentCount());
					break;
				case CommandType::Lighting: {
					const auto light_data = glm::vec4(App.lighting.intensity.value, App.lighting.radius.value, App.lighting.darkness.value, App.ao.active ? App.ao.strength.value : 0.0f);
					ctx->m_lighting_data = light_data;
					ctx->m_prefx_texture->fillFromBuffer(ctx->m_game_framebuffer); // scene copy: the pass rewrites attachment 0
					ctx->m_game_framebuffer->getTexture(4)->bind(true); // albedo: bounced light tint, puddles
					glGenerateMipmap(GL_TEXTURE_2D);
					ctx->m_game_framebuffer->getTexture(5)->bind(true); // force: sets the active unit for glGenerateMipmap
					glGenerateMipmap(GL_TEXTURE_2D); // emission stays bound: PointLights::update reads it back

					// Emission -> discrete point lights (cells of ~8 game px), shifted with the camera and lerped.
					const glm::vec2 gs = glm::vec2(cmd->m_game_size);
					const glm::vec2 shift = cmd->m_light_shift.z > 0.0f ? glm::vec2(cmd->m_light_shift.x, -cmd->m_light_shift.y) : glm::vec2(0.0f);
					auto& pl = ctx->m_point_lights;
					const bool traced = App.depth.active; // 3D: Light Shadows are traced through the height buffer
					// 3D: a light's height above its ground point is that of the nearest caster sprite holding it whose foot is
					// below (torch flame -> torch), else an assumed 32 px. Smoothed per light: pools and shadows never jump.
					struct Caster { glm::vec2 lo, hi, foot; };
					static std::vector<Caster> casters;
					casters.clear();
					if (traced) {
						const Vertex* cv = ctx->m_vertices.data[frame_index].data() + command->draw.start;
						for (uint32_t q = 0; q + 3 < command->draw.count / 6 * 4; q += 4) {
							if (cv[q].flags.w >= 20)
								continue; // wall footprint
							Caster k = { glm::vec2(1e9f), glm::vec2(-1e9f), glm::vec2(cv[q].color2 & 0xFFFF, cv[q].color2 >> 16) - 16384.0f };
							for (uint32_t v = q; v < q + 4; v++) {
								const glm::vec2 p = { glm::detail::toFloat32(cv[v].position.x), glm::detail::toFloat32(cv[v].position.y) };
								k.lo = glm::min(k.lo, p);
								k.hi = glm::max(k.hi, p);
							}
							casters.push_back(k);
						}
					}
					pl.update(3 + (int)log2f((float)RENDERSCALE()), gs, shift, App.lighting.smoothing.value, App.lighting.radius.value,
						(traced ? (int)App.depth.lights.value : 12) - (App.player_light.active && cmd->m_player.z > 0.0f ? 1 : 0), [&](glm::vec2 pos) { // the player light takes a slot
							const glm::vec2 ls = { pos.x, gs.y - pos.y }; // y down
							float h = 32.0f;
							bool found = false;
							for (const auto& k : casters) {
								const float dy = k.foot.y - ls.y;
								if (ls.x >= k.lo.x && ls.x <= k.hi.x && ls.y >= k.lo.y && ls.y <= k.hi.y && dy > 30.0f && dy < 260.0f && (!found || dy < h)) {
									h = dy;
									found = true;
								}
							}
							return h;
						});

					// The player's own light: carried a little in front of the body, at chest height, first in line for a
					// shadow slot (the player's own sprite doesn't shadow it: it stands behind the light).
					if (App.player_light.active && cmd->m_player.z > 0.0f) {
						const int n = std::min(pl.count, PointLights::MAX - 1);
						for (int i = n; i > 0; i--) {
							pl.u_pos[i] = pl.u_pos[i - 1];
							pl.u_color[i] = pl.u_color[i - 1];
							pl.u_height[i] = pl.u_height[i - 1];
						}
						const float h = 64.0f;
						pl.u_pos[0] = { cmd->m_player.x, gs.y - cmd->m_player.y + h - 6.0f, App.player_light.radius.value, App.player_light.strength.value };
						pl.u_color[0] = { 1.0f, 0.88f, 0.7f, 1.0f };
						pl.u_height[0] = { h, 1.0f, 0.0f, 0.0f }; // always shafts, on top of the sticky slots
						pl.count = n + 1;
						pl.shadowed = std::min(pl.shadowed + 1, n + 1); // its slot was kept free in update()
					}
					{ // fight level for the camera: moving lights (spells) near the player
						float f = 0.0f;
						for (const auto& l : pl.lights)
							if (l.still < 0.5f && glm::length(l.pos - gs * 0.5f) < 300.0f)
								f += l.strength;
						App.cam_life.fight = glm::clamp(f / 3.0f, 0.0f, 1.0f);
					}

					// Shadows of the strongest lights: every caster sprite is projected along the ground away from
					// the light (projective, from its foot point and the light height), from SHADOW_SAMPLES points on
					// the light's disk: hard at the feet, soft further out. One channel per light, additive coverage.
					// Wall footprints (flags.w 20/21) are extruded away from the light to infinity: walls block light and cast.
					// ponytail: 12 shadowed lights (three RGBA8 masks, sticky slots chosen in PointLights), characters
					// and walls don't receive.
					constexpr int SHADOW_SAMPLES = 12;
					const int shadowed = (App.shadows.active && !traced && command->draw.count) ? pl.shadowed : 0;
					if (shadowed) {
						ctx->bindFrameBuffer(ctx->m_shadow_framebuffer, false);
						FrameBuffer::setDrawBuffers(3);
						ctx->m_shadow_framebuffer->bind(true); // clears the masks
						ctx->setViewport(ctx->m_shadow_size);
						ctx->bindPipeline(ctx->m_game_pipeline, 0);
						const Vertex* cv = ctx->m_vertices.data[frame_index].data() + command->draw.start;
						const uint32_t cn = command->draw.count / 6 * 4;
						for (int i = 0; i < shadowed; i++) {
							FrameBuffer::setDrawBuffer(i / 4);
							glColorMask(i % 4 == 0, i % 4 == 1, i % 4 == 2, i % 4 == 3);
							// The light stands on the sprite it glows from (torch flame -> torch): the nearest caster
							// whose quad holds the light and whose foot is below it gives the light's height and
							// ground point, and that sprite doesn't shadow its own light. Otherwise: assumed height.
							const glm::vec2 ls = { pl.u_pos[i].x, gs.y - pl.u_pos[i].y }; // y down
							float h = App.shadows.height.value;
							glm::vec2 owner = { -1e6f, -1e6f };
							for (uint32_t q = 0; q + 3 < cn; q += 4) {
								if (cv[q].flags.w >= 20)
									continue; // wall footprint
								glm::vec2 lo(1e9f), hi(-1e9f);
								for (uint32_t v = q; v < q + 4; v++) {
									const glm::vec2 p = { glm::detail::toFloat32(cv[v].position.x), glm::detail::toFloat32(cv[v].position.y) };
									lo = glm::min(lo, p);
									hi = glm::max(hi, p);
								}
								if (ls.x < lo.x || ls.x > hi.x || ls.y < lo.y || ls.y > hi.y)
									continue;
								const glm::vec2 foot = glm::vec2(cv[q].color2 & 0xFFFF, cv[q].color2 >> 16) - 16384.0f;
								const float dy = foot.y - ls.y;
								if (dy > 30.0f && dy < 260.0f && (owner.x < -1e5f || dy < h)) {
									h = dy;
									owner = foot;
								}
							}
							ctx->m_game_pipeline->setUniformVec4f("u_ShadowOwner", { owner, App.shadows.length.value, 0.0f });
							const glm::vec2 ground = { ls.x, ls.y + h };
							for (int k = 0; k < SHADOW_SAMPLES; k++) {
								const float a = 6.2831853f * (k + 0.5f) / SHADOW_SAMPLES;
								const glm::vec2 o = glm::vec2(cosf(a), 0.5f * sinf(a)) * App.shadows.softness.value;
								ctx->m_game_pipeline->setUniformVec4f("u_Shadow", { 1.0f / SHADOW_SAMPLES, ground + o, h });
								glBlendFuncSeparate(GL_ONE, GL_ONE, GL_ONE, GL_ONE); // after the uniform: setUniform rebinds blend 0
								glDrawElementsBaseVertex(GL_TRIANGLES, command->draw.count, GL_UNSIGNED_INT, 0, command->draw.start);
							}
						}
						glColorMask(GL_TRUE, GL_TRUE, GL_TRUE, GL_TRUE);
						ctx->m_game_pipeline->setUniformVec4f("u_Shadow", glm::vec4(0.0f));
						ctx->bindFrameBuffer(ctx->m_game_framebuffer, false);
						ctx->setViewport(cmd->m_game_size * RENDERSCALE());
					}

					// Contact blobs: one soft round shadow under each standing sprite (grounds characters now that
					// D2's skewed shadows are hidden). Sprites sharing a foot point (body parts, gear) are one unit.
					constexpr int MAX_BLOBS = 64;
					glm::vec4 blobs[MAX_BLOBS];
					int blob_count = 0;
					if (App.shadows.active && App.shadows.contact.value > 0.0f) {
						const Vertex* bv = ctx->m_vertices.data[frame_index].data() + command->draw.start;
						const uint32_t bn = command->draw.count / 6 * 4;
						glm::vec4 span[MAX_BLOBS]; // x: min x, y: max x, z: min y (top)
						for (uint32_t q = 0; q + 3 < bn; q += 4) {
							if (bv[q].flags.w >= 20)
								continue; // wall footprint
							const glm::vec2 foot = glm::vec2(bv[q].color2 & 0xFFFF, bv[q].color2 >> 16) - 16384.0f;
							glm::vec2 lo(1e9f), hi(-1e9f);
							for (uint32_t v = q; v < q + 4; v++) {
								const glm::vec2 p = { glm::detail::toFloat32(bv[v].position.x), glm::detail::toFloat32(bv[v].position.y) };
								lo = glm::min(lo, p);
								hi = glm::max(hi, p);
							}
							int b = 0;
							while (b < blob_count && glm::vec2(blobs[b]) != foot)
								b++;
							if (b == blob_count) {
								if (blob_count == MAX_BLOBS)
									continue;
								blobs[blob_count++] = { foot, 0.0f, 0.0f };
								span[b] = { lo.x, hi.x, lo.y, 0.0f };
							} else
								span[b] = { std::min(span[b].x, lo.x), std::max(span[b].y, hi.x), std::min(span[b].z, lo.y), 0.0f };
						}
						for (int b = 0; b < blob_count; b++) {
							// Sized from height (weapons make width jumpy); flat wide objects (waypoints, rugs) get none.
							const float width = span[b].y - span[b].x, height = blobs[b].y - span[b].z;
							const bool upright = height > width * 0.7f && height < 300.0f;
							blobs[b] = { blobs[b].x, gs.y - blobs[b].y, glm::clamp(height * 0.28f, 8.0f, 30.0f), upright ? 1.0f : 0.0f };
						}
					}

					// Ray tracing (64-bit helper, see rt_bridge.h): shadows into the shadow masks, AO + bounced light and
					// reflections on their own units, all at the effects resolution.
					bool rt = false;
					const PerspCam cam = perspCamera(gs);
					if (RTON()) {
						static uint64_t rt_frame = 0;
						const bool rt_reset = rt_frame + 1 != frame_no || cmd->m_light_shift.z <= 0.0f;
						rt_frame = frame_no;
						const glm::uvec2 fx = fxSize(cmd->m_game_size);
						if (ctx->m_shadow_size != fx)
							ctx->createShadowBuffer(cmd->m_game_size);
						const bool rt_shadows = App.rt.shadows && App.shadows.active && pl.shadowed > 0;
						D2RTTrace t = {};
						t.game[0] = gs.x, t.game[1] = gs.y;
						memcpy(t.persp, &cam.p, sizeof t.persp);
						memcpy(t.perspk, &cam.k, sizeof t.perspk);
						t.shift[0] = shift.x, t.shift[1] = shift.y;
						t.intensity = ctx->m_lighting_data.x, t.darkness = ctx->m_lighting_data.z;
						t.lights = std::min(pl.count, D2RT_LIGHTS), t.shadowed = rt_shadows ? std::min(pl.shadowed, 12) : 0;
						t.light_size = App.shadows.softness.value, t.reach2 = App.shadows.reach.value * App.shadows.reach.value;
						t.effects = (rt_shadows ? 1u : 0u) | (App.rt.ao ? 2u : 0u) | (App.rt.gi ? 4u : 0u) | (App.rt.refl ? 8u : 0u);
						t.ao_radius = App.rt.ao_radius.value, t.gi_reach = App.rt.gi_reach.value;
						t.refl_length = App.rt.refl_length.value, t.gloss = App.rt.refl_gloss.value;
						t.ao_rays = App.rt.ao_rays.value, t.gi_rays = App.rt.gi_rays.value, t.shadow_rays = App.rt.shadow_rays.value;
						t.temporal = App.rt.accumulation.value;
						t.detail = (float)App.rt.detail.items[App.rt.detail.selected].value;
						for (int i = 0; i < t.lights; i++) {
							memcpy(t.light_pos[i], &pl.u_pos[i], 16);
							memcpy(t.light_color[i], &pl.u_color[i], 16);
							t.light_height[i] = pl.u_height[i].x;
						}
						rt = rtbridge::rayTrace(glm::uvec2(cmd->m_game_size * RENDERSCALE()), fx, ctx->m_game_framebuffer->getId(), ctx->m_shadow_framebuffer->getId(), TEXTURE_SLOT_RT, t, rt_reset);
						glBindFramebuffer(GL_FRAMEBUFFER, ctx->m_game_framebuffer->getId()); // what FrameBuffer's cache believes
					}
					const bool rt_shadows = rt && App.rt.shadows, rt_ao = rt && App.rt.ao, rt_gi = rt && App.rt.gi, rt_refl = rt && App.rt.refl;

					// 3D shadows of the lights and the sun, light shafts and mist are soft and need many height reads: traced once at
					// the effects resolution, the full-size pass below reads them back.
					const bool trace_shadows = traced && App.shadows.active && pl.shadowed > 0 && !rt_shadows; // ray traced: the masks are filled
					const bool trace_pass = trace_shadows || App.fog.active || (traced && (App.shafts.active || App.sun.active));
					for (Pipeline* lp : { ctx->m_trace_pipeline.get(), ctx->m_lighting_pipeline.get() }) { // the last one stays bound
						if (lp == ctx->m_trace_pipeline.get() && !trace_pass)
							continue;
						lp->setUniformVec4f("u_Lighting", light_data);
						lp->setUniformVec4f("u_RT", { 0.0f, rt_ao ? App.rt.ao_strength.value : 0.0f, rt_gi ? App.rt.gi_strength.value : 0.0f, rt_refl ? App.rt.refl_strength.value : 0.0f });
						lp->setUniform1i("u_BlobCount", blob_count);
						lp->setUniform1f("u_BlobStrength", App.shadows.contact.value);
						if (blob_count)
							lp->setUniformVec4fv("u_Blobs", blobs, blob_count);
						lp->setUniformVec4f("u_GameSize", { gs, 0.0f, 0.0f });
						lp->setUniformVec4f("u_AOParams", { App.ao.contact.value, App.ao.contact_length.value, App.ao.cavity.value, App.ao.cavity_radius.value });
						lp->setUniform1f("u_AOBlur", App.ao.blur.value);
						const float lod = 4.0f + log2f((float)RENDERSCALE()); // ~16 game px
						lp->setUniformVec4f("u_GI", { App.gi.active && !rt_gi ? App.gi.strength.value : 0.0f, lod, 1.0f / (App.gi.reach.value * App.gi.reach.value), 0.0f });
						lp->setUniformVec4f("u_Depth", { App.depth.active ? 1.0f : 0.0f, (traced && App.shadows.active) ? App.shadows.strength.value : 0.0f, App.depth.thickness.value, (traced && App.shadows.active) ? (float)pl.shadowed : 0.0f });
						lp->setUniformVec4f("u_Origin", { pl.origin, 0.0f, 0.0f });
						lp->setUniformVec4f("u_Depth2", { App.shadows.softness.value, App.shadows.reach.value * App.shadows.reach.value, App.depth.fog.value, App.lighting.relief_objects.value });
						lp->setUniform1i("u_DepthDebug", App.depth.active && App.depth.debug ? 1 : 0);
						lp->setUniformVec4f("u_Persp", cam.p);
						lp->setUniformVec4f("u_PerspK", cam.k);
						lp->setUniformVec4f("u_POM", { App.pom.active ? App.pom.depth.value : 0.0f, 0.0f, 0.0f, 0.0f });
						static const auto fog_t0 = std::chrono::steady_clock::now(); // the mist drifts in real time
						const float fog_t = std::chrono::duration<float>(std::chrono::steady_clock::now() - fog_t0).count();
						const float cave = App.air.active ? App.air.cave_mist.value * (1.0f - ctx->m_outdoor) : 0.0f; // indoors: denser, reaching further in
						lp->setUniformVec4f("u_Fog", { App.fog.active ? App.fog.density.value * (1.0f + cave) : 0.0f, App.fog.height.value, fog_t, App.fog.start.value * (1.0f - 0.5f * cave) });
						const float rad = 0.0174533f;
						const float az = App.sun.direction.value * rad, el = App.sun.elevation.value * rad;
						const bool d3 = App.depth.active;
						lp->setUniform1f("u_Frame", TEMPORAL() ? (float)(frame_no % 64) : 0.0f);
						lp->setUniformVec4f("u_Bloom", { App.glow.active ? App.glow.strength.value : 0.0f, App.glow.radius.value, App.glow.active ? App.glow.halos.value : 0.0f, log2f((float)RENDERSCALE()) });
						lp->setUniformVec4f("u_Sun", { cosf(az) * cosf(el), sinf(el), sinf(az) * cosf(el), App.sun.active && d3 ? App.sun.strength.value * ctx->m_outdoor : 0.0f });
						lp->setUniformVec4f("u_Sun2", { App.sun.clouds.value, 0.0f, 0.0f, 0.0f });
						lp->setUniformVec4f("u_SSAO", { App.ssao.active && d3 && !rt_ao ? App.ssao.strength.value : 0.0f, App.ssao.radius.value, 0.0f, 0.0f });
						lp->setUniformVec4f("u_SSR", { App.ssr.active && d3 && !rt_refl ? App.ssr.strength.value : 0.0f, App.ssr.gloss.value, App.specular.active && d3 ? App.specular.strength.value : 0.0f, App.specular.shininess.value });
						lp->setUniformVec4f("u_Haze", { App.haze.active ? App.haze.strength.value : 0.0f, App.haze.start.value, 0.0f, 0.0f });
						lp->setUniformVec4f("u_Tint", { glm::mix(glm::vec3(1.0f), ctx->m_air_tint, App.air.active ? App.air.strength.value : 0.0f), 0.0f });
						lp->setUniformVec4f("u_Round", { App.round.active ? App.round.strength.value : 0.0f, App.round.reach.value, 0.0f, 0.0f });
						lp->setUniformVec4f("u_Shafts", { App.shafts.active && d3 ? App.shafts.strength.value : 0.0f, App.shafts.sun.value, 0.0f, 0.0f });
						lp->setUniformVec4f("u_Particles", { App.particles.active && d3 ? App.particles.density.value : 0.0f, App.particles.brightness.value, App.particles.fireflies.value, 0.0f });
						lp->setUniformVec4f("u_Water", { App.water.active && d3 ? App.water.strength.value : 0.0f, App.water.size.value, App.water.speed.value, 0.0f });
						lp->setUniformVec4f("u_Rim", { App.rim.active ? App.rim.strength.value : 0.0f, App.rim.width.value, 0.0f, 0.0f });
						lp->setUniformVec4f("u_Wet", { App.wet.active ? ctx->m_wetness : 0.0f, App.wet.darken.value, App.wet.reflections.value, App.wet.length.value });
						lp->setUniformVec4f("u_ShadowParams", { (float)shadowed, App.shadows.strength.value, App.shadows.reach.value, App.lighting.relief.value });
						lp->setUniform1i("u_LightCount", pl.count);
						if (pl.count) {
							lp->setUniformVec4fv("u_LightPos", pl.u_pos, pl.count);
							lp->setUniformVec4fv("u_LightColor", pl.u_color, pl.count);
							lp->setUniformVec4fv("u_LightHeight", pl.u_height, pl.count);
						}
						const bool full = lp == ctx->m_lighting_pipeline.get();
						lp->setUniformVec4f("u_Trace", full ? glm::vec4(0.0f, 0.0f, 0.0f, trace_pass ? 1.0f : 0.0f) : glm::vec4(glm::vec2(fxSize(cmd->m_game_size)) / gs, 0.0f, trace_shadows ? 1.0f : 0.0f));
					}
					if (trace_pass) {
						if (ctx->m_shadow_size != fxSize(cmd->m_game_size)) { // effects resolution changed in the menu
							ctx->createShadowBuffer(cmd->m_game_size);
							ctx->bindFrameBuffer(ctx->m_game_framebuffer, false); // re-binds the lighting pass's own target below
						}
						ctx->bindFrameBuffer(ctx->m_shadow_framebuffer, false);
						GLenum targets[5];
						for (GLenum i = 0; i < 5; i++) // masks the ray tracing or the 2D shadows filled stay as they are
							targets[i] = i < 3 && !trace_shadows ? GL_NONE : GL_COLOR_ATTACHMENT0 + i;
						glDrawBuffers(5, targets);
						ctx->setViewport(ctx->m_shadow_size);
						ctx->bindPipeline(ctx->m_trace_pipeline);
						ctx->drawQuad();
						ctx->bindFrameBuffer(ctx->m_game_framebuffer, false);
						ctx->setViewport(cmd->m_game_size * RENDERSCALE());
					}
					FrameBuffer::setDrawBuffer(0);
					ctx->bindPipeline(ctx->m_lighting_pipeline); // program change also resets the game pipeline blend cache
					ctx->drawQuad();
					ctx->bindPipeline(ctx->m_game_pipeline, command->index);
					FrameBuffer::setDrawBuffers(ctx->m_game_framebuffer->getAttachmentCount());
				} break;
				case CommandType::TAA: {
					const glm::vec2 gs = glm::vec2(cmd->m_game_size);
					const glm::ivec2 rs = glm::ivec2(cmd->m_game_size * RENDERSCALE());
					const bool valid = ctx->m_taa_valid && taa_frame + 1 == frame_no && cmd->m_light_shift.z > 0.0f;
					taa_frame = frame_no;
					ctx->m_prefx_texture->fillFromBuffer(ctx->m_game_framebuffer); // current frame
					ctx->bindFrameBuffer(ctx->m_taa_framebuffer, false);
					ctx->bindPipeline(ctx->m_taa_pipeline);
					ctx->m_taa_pipeline->setUniformVec4f("u_TAA", { cmd->m_light_shift.x / gs.x, -cmd->m_light_shift.y / gs.y, App.taa.blend.value, valid ? 1.0f : 0.0f });
					ctx->m_taa_pipeline->setUniformVec4f("u_TAAMotion", { 1.0f / gs.x, 1.0f / gs.y, (float)rs.x, (float)rs.y });
					const PerspCam cam = perspCamera(gs);
					ctx->m_taa_pipeline->setUniformVec4f("u_Persp", cam.p);
					ctx->m_taa_pipeline->setUniformVec4f("u_PerspK", cam.k);
					ctx->m_taa_pipeline->setUniformVec4f("u_DOF", glm::vec4(0.0f));
					bool dlss = false;
					if (DLSSON()) { // NVIDIA DLSS resolves the frame instead of TAA (64-bit helper, see rt_bridge.h)
						dlss = rtbridge::process(glm::uvec2(rs), fxSize(cmd->m_game_size), ctx->m_game_framebuffer->getId(), ctx->m_taa_framebuffer->getId(), [&] {
							ctx->m_taa_pipeline->setUniformVec4f("u_DOF", { 0.0f, 0.0f, 0.0f, 2.0f }); // guides pass
							ctx->drawQuad();
							ctx->m_taa_pipeline->setUniformVec4f("u_DOF", glm::vec4(0.0f));
						}, jitter_px, !valid);
						glBindFramebuffer(GL_FRAMEBUFFER, ctx->m_taa_framebuffer->getId()); // what FrameBuffer's cache believes
					}
					if (!dlss)
						ctx->drawQuad();
					ctx->m_taa_history->fillFromBuffer(ctx->m_taa_framebuffer);
					// the result replaces the game image; FrameBuffer's binding cache still holds the TAA framebuffer
					glBindFramebuffer(GL_DRAW_FRAMEBUFFER, ctx->m_game_framebuffer->getId());
					const GLenum att0 = GL_COLOR_ATTACHMENT0;
					glDrawBuffers(1, &att0);
					if (App.dof.active) { // depth of field drawn from the resolved frame (history stays sharp)
						ctx->m_taa_pipeline->setUniformVec4f("u_DOF", { App.dof.blur.value, App.dof.focus.value, 120.0f, 1.0f });
						ctx->drawQuad();
					} else
						glBlitFramebuffer(0, 0, rs.x, rs.y, 0, 0, rs.x, rs.y, GL_COLOR_BUFFER_BIT, GL_NEAREST);
					glBindFramebuffer(GL_FRAMEBUFFER, ctx->m_taa_framebuffer->getId());
					ctx->bindFrameBuffer(ctx->m_game_framebuffer, false);
					ctx->m_taa_valid = true;
					ctx->setJitter(glm::vec2(0.0f)); // UI and HUD stay put
					ctx->bindPipeline(ctx->m_game_pipeline, command->index);
					FrameBuffer::setDrawBuffers(ctx->m_game_framebuffer->getAttachmentCount());
				} break;
				case CommandType::Begin:
					if (cmd->m_screen == GameScreen::Movie) {
						ctx->bindDefaultFrameBuffer();
						ctx->setViewport(App.window.size);
					} else {
						ctx->bindFrameBuffer(ctx->m_game_framebuffer, ISGLIDE3X());
						ctx->setViewport(cmd->m_game_size * RENDERSCALE());
					}
					break;
				case CommandType::Submit:
					if (cmd->m_screen == GameScreen::Movie) {
						ctx->bindPipeline(ctx->m_movie_pipeline);
						ctx->drawQuad();
					} else {
						if (App.sharpen.active) {
							const auto sharpen_data = glm::vec3(App.sharpen.strength.value, App.sharpen.clamp.value, App.sharpen.radius.value);
							if (ctx->m_sharpen_data != sharpen_data) {
								ctx->m_postfx_ubo->updateDataVec4f("sharpen", glm::vec4(sharpen_data, 1.0f));
								ctx->m_sharpen_data = sharpen_data;
							}
						}

						if (ISGLIDE3X()) {
							if (App.bloom.active) {
								const auto bloom_data = glm::vec2(App.bloom.exposure.value, App.bloom.gamma.value);
								if (ctx->m_bloom_data != bloom_data) {
									ctx->m_bloom_ubo->updateDataVec2f("bloom", bloom_data);
									ctx->m_bloom_data = bloom_data;
								}
							}
						} else {
							ctx->bindPipeline(ctx->m_game_pipeline);
							ctx->drawQuad();
						}

						if (App.sharpen.active || App.fxaa.active)
							Upscaler::Instance().process(ctx->m_game_framebuffer, vp_size, vp_offset, ctx->m_postfx_framebuffer);
						else
							Upscaler::Instance().process(ctx->m_game_framebuffer, vp_size, vp_offset);

						if (App.sharpen.active) {
							if (App.fxaa.active)
								ctx->m_postfx_texture->fillFromBuffer(ctx->m_postfx_framebuffer);
							else {
								ctx->bindDefaultFrameBuffer();
								ctx->setViewport(vp_size, vp_offset);
							}
							ctx->bindPipeline(ctx->m_postfx_pipeline);
							ctx->drawQuad(App.fxaa.active);
						}

						if (App.fxaa.active) {
							if (App.gl_caps.compute_shader) {
								ctx->m_postfx_texture->fillFromBuffer(ctx->m_postfx_framebuffer);
								ctx->m_fxaa_compute_pipeline->dispatchCompute(App.fxaa.presets.selected, ctx->m_fxaa_work_size, GL_SHADER_IMAGE_ACCESS_BARRIER_BIT);
							}
							ctx->bindDefaultFrameBuffer();
							ctx->setViewport(vp_size, vp_offset);
							ctx->bindPipeline(ctx->m_postfx_pipeline);
							ctx->drawQuad(2 + App.gl_caps.compute_shader, App.fxaa.presets.selected);
						}

						if (useHDTextLayer() && cmd->m_vertex_mod_ingame_count) {
							ctx->m_game_framebuffer->getTexture(3)->bind(true);
							glBindBuffer(GL_ARRAY_BUFFER, ctx->m_vertex_mod_buffer);
							ctx->bindPipeline(ctx->m_mod_pipeline);
							ctx->m_mod_pipeline->setUniform1i("u_HDOcclude", 1);
							VertexMod::bindingDescription();
							glDrawElements(GL_TRIANGLES, cmd->m_vertex_mod_ingame_count / 4 * 6, GL_UNSIGNED_INT, 0);
							ctx->m_mod_pipeline->setUniform1i("u_HDOcclude", 0);
							glBindBuffer(GL_ARRAY_BUFFER, ctx->m_vertex_buffer);
							Vertex::bindingDescription();
						}
					}
					break;
				case CommandType::TakeScreenShot:
					ctx->takeScreenShot();
					break;
			}
		}

		if (cmd->m_vertex_mod_count) {
			glBufferSubData(GL_ARRAY_BUFFER, 0, cmd->m_vertex_mod_count * sizeof(VertexMod), ctx->m_vertices_mod.data[frame_index].data());

			ctx->bindPipeline(ctx->m_mod_pipeline);
			if (cmd->m_hd_text_mask.active) {
				ctx->m_mod_pipeline->setUniformVec4f("u_TextMask", cmd->m_hd_text_mask.metrics);
				ctx->m_mod_pipeline->setUniform1i("u_IsMasking", cmd->m_hd_text_mask.masking);
				cmd->m_hd_text_mask.active = false;
			}

			VertexMod::bindingDescription();
			glDrawElements(GL_TRIANGLES, cmd->m_vertex_mod_count / 4 * 6, GL_UNSIGNED_INT, 0);
		}

		GLsync sync = glFenceSync(GL_SYNC_GPU_COMMANDS_COMPLETE, 0);
		glFlush();
		glClientWaitSync(sync, 0, GL_TIMEOUT_IGNORED);
		glDeleteSync(sync);

		ReleaseSemaphore(ctx->m_semaphore_gpu[frame_index], 1, NULL);
		option::Menu::instance().draw();
		SwapBuffers(App.hdc);

		if (ctx->m_limiter.active) {
			WaitForSingleObject(ctx->m_limiter.timer, (DWORD)ctx->m_limiter.frame_len_ms + 1);
			ctx->m_limiter.due_time.QuadPart += ctx->m_limiter.frame_len_ns;
			SetWaitableTimer(ctx->m_limiter.timer, &ctx->m_limiter.due_time, 0, NULL, NULL, FALSE);
		}

		frame_index = (frame_index + 1) % (App.frame_latency + 1);
	}

	wglMakeCurrent(NULL, NULL);
	for (uint32_t i = 0; i < 2; i++)
		ReleaseSemaphore(ctx->m_semaphore_gpu[i], 1, NULL);
}

// The sprite shader holds one filter, chosen when it's built: with both in it the steering kernel costs twice as much.
void Context::createGamePipeline()
{
	m_xbr = !App.sprite_filter.steer;
	const std::string source = std::string(m_xbr ? "#define XBR 1\n" : "") + g_shader_glide;
	PipelineCreateInfo game_pipeline_ci = { "glide" };
	game_pipeline_ci.version = { 3, 3 };
	game_pipeline_ci.shader = source.c_str();
	game_pipeline_ci.bindings = {
		{ BindingType::UniformBuffer, "ubo_Colors", m_game_color_ubo->getBinding() },
		{ BindingType::Texture, "u_Texture", TEXTURE_SLOT_DEFAULT, &m_glide_texture },
	};
	game_pipeline_ci.attachment_blends.clear();
	for (auto& blend : g_blend_types) {
		const auto hd_punch = (blend.second.second == BlendType::One_Zero) ? BlendType::One_Zero : BlendType::Zero_One;
		// Opaque draws alpha-blend so soft sprite edges (shader alpha < 1) blend; everything else writes alpha 1.
		const auto color = (blend.second.second == BlendType::One_Zero) ? BlendType::SAlpha_OneMinusSAlpha : blend.second.second;
		const auto height = (blend.second.second == BlendType::One_Zero) ? BlendType::SAlpha_OneMinusSAlpha : BlendType::Zero_One; // opaque only
		// emission: opaque draws replace it (a wall in front hides the fire behind it from bloom), the rest add
		const auto emit = (blend.second.second == BlendType::One_Zero) ? BlendType::One_Zero : BlendType::One_One_AlphaSet;
		game_pipeline_ci.attachment_blends.push_back({ color, BlendType::SAlpha_OneMinusSAlpha, BlendType::SAlpha_OneMinusSAlpha, hd_punch, color, emit, height, height });
	}
	m_game_pipeline = Context::createPipeline(game_pipeline_ci);
	m_jitter_loc = m_persp_loc = -2;
	m_sprite_filter_data = glm::vec4(-1.0f);
}

void Context::createShadowBuffer(glm::uvec2 game_size)
{
	FrameBufferCreateInfo shadow_framebuffer_ci;
	m_shadow_size = fxSize(game_size);
	shadow_framebuffer_ci.size = m_shadow_size;
	shadow_framebuffer_ci.attachments = {
		{ TEXTURE_SLOT_SHADOW, { 0.0f, 0.0f, 0.0f, 0.0f }, { GL_LINEAR, GL_LINEAR }, { GL_RGBA8, GL_RGBA } },
		{ TEXTURE_SLOT_SHADOW2, { 0.0f, 0.0f, 0.0f, 0.0f }, { GL_LINEAR, GL_LINEAR }, { GL_RGBA8, GL_RGBA } },
		{ TEXTURE_SLOT_SHADOW3, { 0.0f, 0.0f, 0.0f, 0.0f }, { GL_LINEAR, GL_LINEAR }, { GL_RGBA8, GL_RGBA } },
		{ TEXTURE_SLOT_AIR, { 0.0f, 0.0f, 0.0f, 0.0f }, { GL_NEAREST, GL_NEAREST }, { GL_RGBA16F, GL_RGBA } }, // the trace pass's light shafts and sun shadow
		{ TEXTURE_SLOT_MIST, { 0.0f, 0.0f, 0.0f, 0.0f }, { GL_NEAREST, GL_NEAREST }, { GL_RGBA16F, GL_RGBA } },
	};
	m_shadow_framebuffer = Context::createFrameBuffer(shadow_framebuffer_ci);
}

void Context::onResize(glm::uvec2 w_size, glm::uvec2 g_size, uint32_t bpp)
{
	static glm::uvec2 game_size = { 0, 0 };
	static uint32_t color_bpp = 8;
	bool game_resized = game_size != g_size || color_bpp != bpp;
	game_size = g_size;
	color_bpp = bpp;

	static glm::uvec2 window_size = { 0, 0 };
	bool window_resized = window_size != w_size;
	window_size = w_size;

	if (game_resized) {
		glm::mat4 mvp = glm::ortho(0.0f, (float)game_size.x, (float)game_size.y, 0.0f);
		modules::HDText::Instance().setMVP(mvp);
		m_mod_pipeline->setUniformMat4f("u_MVP", mvp);

		FrameBufferCreateInfo frambuffer_ci;
		frambuffer_ci.size = game_size * RENDERSCALE();
		if (ISGLIDE3X())
			frambuffer_ci.attachments = {
				{ TEXTURE_SLOT_GAME, { 0.0f, 0.0f, 0.0f, 1.0f }, { GL_LINEAR, GL_LINEAR } },
				{ TEXTURE_SLOT_MAP, { 0.0f, 0.0f, 0.0f, 0.0f } },
				{ TEXTURE_SLOT_MASK, { 0.0f, 0.0f, 0.0f, 0.0f }, { GL_LINEAR, GL_LINEAR }, { GL_R8, GL_RED } },
				{ TEXTURE_SLOT_HDTEXT, { 0.0f, 0.0f, 0.0f, 0.0f }, { GL_LINEAR, GL_LINEAR } },
				{ TEXTURE_SLOT_ALBEDO, { 0.0f, 0.0f, 0.0f, 0.0f }, { GL_LINEAR_MIPMAP_LINEAR, GL_NEAREST } }, // mips: surroundings' color
				{ TEXTURE_SLOT_EMISSION, { 0.0f, 0.0f, 0.0f, 0.0f }, { GL_LINEAR_MIPMAP_LINEAR, GL_LINEAR }, { GL_RGBA16F, GL_RGBA } },
				{ TEXTURE_SLOT_HEIGHT, { 0.0f, 0.0f, 0.0f, 0.0f }, { GL_NEAREST, GL_NEAREST }, { GL_RG16F, GL_RG } },
				{ TEXTURE_SLOT_MOTION, { 0.0f, 0.0f, 0.0f, 0.0f }, { GL_NEAREST, GL_NEAREST }, { GL_RG16F, GL_RG } },
			};
		else
			frambuffer_ci.attachments = { { TEXTURE_SLOT_GAME } };
		m_game_framebuffer = Context::createFrameBuffer(frambuffer_ci);

		if (ISGLIDE3X()) {
			m_game_pipeline->setUniformMat4f("u_MVP", mvp);

			m_bloom_ubo->updateDataVec2f("rel_size", { 4.0f / game_size.x, 4.0f / game_size.y });
			m_bloom_tex_size = { game_size.x / 4, game_size.y / 4 };
			m_bloom_work_size = { ceil((float)m_bloom_tex_size.x / 16), ceil((float)m_bloom_tex_size.y / 16) };

			FrameBufferCreateInfo bloom_frambuffer_ci;
			bloom_frambuffer_ci.size = m_bloom_tex_size;
			bloom_frambuffer_ci.attachments = { { TEXTURE_SLOT_BLOOM1, {}, { GL_LINEAR, GL_LINEAR } } };
			m_bloom_framebuffer = Context::createFrameBuffer(bloom_frambuffer_ci);
			if (App.gl_caps.compute_shader)
				m_bloom_framebuffer->getTexture()->bindImage(IMAGE_UNIT_BLUR);

			TextureCreateInfo bloom_texture_ci;
			bloom_texture_ci.size = m_bloom_tex_size;
			bloom_texture_ci.slot = TEXTURE_SLOT_BLOOM2;
			bloom_texture_ci.filter = { GL_LINEAR, GL_LINEAR };
			m_bloom_texture = Context::createTexture(bloom_texture_ci);

			createShadowBuffer(game_size);

			TextureCreateInfo prefx_texture_ci;
			prefx_texture_ci.size = game_size * RENDERSCALE();
			prefx_texture_ci.slot = TEXTURE_SLOT_PREFX;
			m_prefx_texture = Context::createTexture(prefx_texture_ci);

			TextureCreateInfo taa_texture_ci;
			taa_texture_ci.size = game_size * RENDERSCALE();
			taa_texture_ci.slot = TEXTURE_SLOT_TAA;
			taa_texture_ci.filter = { GL_LINEAR, GL_LINEAR }; // history is read at sub-pixel unit motion
			taa_texture_ci.format = { GL_RGBA16F, GL_RGBA };
			m_taa_history = Context::createTexture(taa_texture_ci);
			FrameBufferCreateInfo taa_framebuffer_ci;
			taa_framebuffer_ci.size = game_size * RENDERSCALE();
			taa_framebuffer_ci.attachments = { { TEXTURE_SLOT_TAA_OUT, { 0.0f, 0.0f, 0.0f, 1.0f }, { GL_NEAREST, GL_NEAREST }, { GL_RGBA16F, GL_RGBA } } };
			m_taa_framebuffer = Context::createFrameBuffer(taa_framebuffer_ci);
			m_taa_valid = false;
		} else {
			TextureCreateInfo texture_ci;
			texture_ci.size = game_size;
			if (color_bpp == 8)
				texture_ci.format = { GL_R8, GL_RED };
			else
				texture_ci.format = { GL_RGBA8, GL_BGRA };
			texture_ci.filter = { GL_LINEAR, GL_LINEAR };
			m_game_texture = Context::createTexture(texture_ci);
		}
	}

	if (window_resized) {
		glm::vec2 scale = { (float)window_size.x / 640, (float)window_size.y / 360 };
		float offset_x = ((scale.x > scale.y) ? scale.x / scale.y : 1.0f) * 1.00f;
		float offset_y = ((scale.x < scale.y) ? scale.y / scale.x : 1.0f) * 0.75f;
		m_movie_pipeline->setUniformMat4f("u_MVP", glm::ortho(-1.0f * offset_x, 1.0f * offset_x, 1.0f * offset_y, -1.0f * offset_y));
	}

	if (game_resized || window_resized) {
		FrameBufferCreateInfo frambuffer_ci;
		frambuffer_ci.size = App.viewport.size;
		frambuffer_ci.attachments = { { TEXTURE_SLOT_POSTFX1, {}, { GL_LINEAR, GL_LINEAR } } };
		m_postfx_framebuffer = Context::createFrameBuffer(frambuffer_ci);
		if (App.gl_caps.compute_shader)
			m_postfx_framebuffer->getTexture()->bindImage(IMAGE_UNIT_FXAA);

		m_fxaa_work_size = { ceil((float)App.viewport.size.x / 16), ceil((float)App.viewport.size.y / 16) };

		TextureCreateInfo texture_ci;
		texture_ci.size = App.viewport.size;
		texture_ci.slot = TEXTURE_SLOT_POSTFX2;
		texture_ci.filter = { GL_LINEAR, GL_LINEAR };
		m_postfx_texture = Context::createTexture(texture_ci);

		onShaderChange();
	}

	m_postfx_ubo->updateDataVec2f("rel_size", { 1.0f / App.viewport.size.x, 1.0f / App.viewport.size.y });
	m_mod_pipeline->setUniformVec2f("u_Scale", App.viewport.scale);

	const glm::ivec2 vp_size = { App.viewport.stretched.x ? App.window.size.x : App.viewport.size.x, App.viewport.stretched.y ? App.window.size.y : App.viewport.size.y };
	const glm::ivec2 vp_offset = { App.viewport.stretched.x ? 0 : App.viewport.offset.x, App.viewport.stretched.y ? 0 : App.viewport.offset.y };
	m_mod_pipeline->setUniformVec4f("u_Viewport", { (float)vp_offset.x, (float)vp_offset.y, (float)vp_size.x, (float)vp_size.y });

	modules::MiniMap::Instance().resize();
	toggleVsync();
}

void Context::onShaderChange()
{
	if (m_current_shader != App.shader.selected) {
		if (!Upscaler::Instance().loadPreset())
			Upscaler::Instance().loadDefaultPreset();
	}

	Upscaler::Instance().setupPasses();
	m_current_shader = App.shader.selected;
}

// glProgramUniform (GL 4.1): Pipeline::setUniform* would bind the game program at blend index 0 mid-frame
void Context::setPersp(glm::vec4 p, glm::vec4 k, glm::vec4 player)
{
	if (!glProgramUniform4f)
		return;
	if (m_persp_loc == -2) {
		m_persp_loc = glGetUniformLocation(m_game_pipeline->getId(), "u_Persp");
		m_perspk_loc = glGetUniformLocation(m_game_pipeline->getId(), "u_PerspK");
		m_player_loc = glGetUniformLocation(m_game_pipeline->getId(), "u_Player");
	}
	if (m_player_loc >= 0)
		glProgramUniform4f(m_game_pipeline->getId(), m_player_loc, player.x, player.y, player.z, player.w);
	if (m_persp_loc >= 0)
		glProgramUniform4f(m_game_pipeline->getId(), m_persp_loc, p.x, p.y, p.z, p.w);
	if (m_perspk_loc >= 0)
		glProgramUniform4f(m_game_pipeline->getId(), m_perspk_loc, k.x, k.y, k.z, k.w);
}

void Context::setJitter(glm::vec2 ndc)
{
	if (!glProgramUniform2f)
		return;
	if (m_jitter_loc == -2)
		m_jitter_loc = glGetUniformLocation(m_game_pipeline->getId(), "u_Jitter");
	if (m_jitter_loc >= 0)
		glProgramUniform2f(m_game_pipeline->getId(), m_jitter_loc, ndc.x, ndc.y);
}

void Context::onStageChange()
{
	if (App.game.screen == GameScreen::Movie)
		return;

	switch (App.game.draw_stage) {
		case DrawStage::World:
			break;
		case DrawStage::UI: {
			d2::automapenabled = *d2::automap_on;
			if (modules::MiniMap::Instance().isActive() && !*d2::automap_on) {
				*d2::automap_on = 1;
			}

			const bool world = ISGLIDE3X() && App.game.screen == GameScreen::InGame && *d2::screen_shift != SCREENPANEL_BOTH;
			if (world && (App.lighting.active || TEMPORAL())) {
				flushVertices();
				glm::ivec2 shift = { 0, 0 };
				const bool valid = modules::MotionPrediction::Instance().worldScreenDelta(shift);
				m_command_buffer[m_frame_index].m_light_shift = { (float)shift.x, (float)shift.y, valid ? 1.0f : 0.0f };
				m_command_buffer[m_frame_index].m_player = { m_player_foot, m_player_seen ? 1.0f : 0.0f }; // per frame: the render thread lags behind
			}
			if (world && App.lighting.active) {
				uint32_t casters = 0;
				if ((App.shadows.active || App.depth.active) && m_vertices.start + m_casters.size() < MAX_VERTICES) {
					casters = (uint32_t)m_casters.size();
					memcpy(m_vertices.ptr, m_casters.data(), casters * sizeof(Vertex));
				}
				m_command_buffer[m_frame_index].lighting(m_vertices.start, casters, m_current_blend_index);
				m_vertices.ptr += casters;
				m_vertices.start += casters;
				m_casters.clear();
			}
			if (world && TEMPORAL())
				m_command_buffer[m_frame_index].pushCommand(CommandType::TAA, m_current_blend_index);

			if (ISGLIDE3X() && (App.bloom.active || App.lut.selected) && *d2::screen_shift != SCREENPANEL_BOTH) {
				flushVertices();
				m_command_buffer[m_frame_index].pushCommand(CommandType::PreFx, m_current_blend_index);
			}
		} break;
		case DrawStage::Map:
			if (modules::MiniMap::Instance().isActive()) {
				flushVertices();
				m_blend_locked = true;
				m_command_buffer[m_frame_index].pushCommand(CommandType::SetBlendState, 3);
				setVertexFlagW(1 + !d2::automapenabled);
			}
			break;
		case DrawStage::Map2:
			if (modules::MiniMap::Instance().isActive()) {
				flushVertices();
				m_blend_locked = false;
				m_command_buffer[m_frame_index].pushCommand(CommandType::SetBlendState, m_current_blend_index);
				setVertexFlagW(0);
			}
			break;
		case DrawStage::HUD:
			if (modules::MiniMap::Instance().isActive()) {
				flushVertices();
				m_blend_locked = false;
				m_command_buffer[m_frame_index].pushCommand(CommandType::SetBlendState, m_current_blend_index);
				setVertexFlagW(0);

				modules::MiniMap::Instance().draw();
				*d2::automap_on = d2::automapenabled;
			}
			modules::HDText::Instance().drawEntryText();
			modules::HDText::drawFpsCounter();
			break;
		case DrawStage::CursorItem:
			flushVertices();
			setVertexFlagW(10);
			break;
		case DrawStage::Cursor:
#ifdef _HDTEXT
			modules::HDText::showSampleText();
#endif
			flushVertices();
			setVertexFlagW(10);
			appendDelayedObjects();
			modules::HDCursor::Instance().draw();
			break;
	}
}

void Context::setBlendState(uint32_t index)
{
	flushVertices();
	m_current_blend_index = g_blend_types.at(index).first;
	if (!m_blend_locked)
		m_command_buffer[m_frame_index].pushCommand(CommandType::SetBlendState, m_current_blend_index);
}

void Context::beginFrame()
{
	if (!App.wndproc && App.game.screen == GameScreen::Menu)
		App.wndproc = (WNDPROC)SetWindowLongA(App.hwnd, GWL_WNDPROC, (LONG)win32::WndProc);

	m_vertices.count = m_vertices.start = 0;
	m_vertices.ptr = m_vertices.data[m_frame_index].data();
	m_casters.clear();
	m_player_seen = false;

	{ // Wet floors: rain soaks the ground in a few seconds and it dries over half a minute; a new area starts dry.
		const auto now = std::chrono::steady_clock::now();
		const float dt = std::min(std::chrono::duration<float>(now - m_wet_time).count(), 0.25f);
		m_wet_time = now;
		const int level = App.game.screen == GameScreen::InGame ? *d2::level_no : -1;
		const bool snow = level >= 109 && level <= 136; // ponytail: act 5 snow comes through the same particles; by level
		const float target = (m_weather_vertices > 16 && !snow) ? 1.0f : 0.0f;
		if (level != m_wet_level)
			m_wetness = 0.0f;
		m_wet_level = level;
		m_wetness += (target - m_wetness) * std::min(dt / (target > m_wetness ? 4.0f : 25.0f), 1.0f);
		// Sun/moon: outdoors by Levels.txt IsInside (record +0x08); 1.13c only. ponytail: other versions stay inside.
		const uint8_t* txt = (level > 0 && isVer(V_113c)) ? d2::getLevelTxt(level) : nullptr;
		const float outdoor = txt && !txt[8] ? 1.0f : 0.0f;
		// Air color per act (Levels.txt act, record +0x03): grey-green, sand, swamp green, ember red, cold blue.
		static const glm::vec3 tints[5] = { { 0.9f, 1.0f, 0.92f }, { 1.18f, 1.0f, 0.74f }, { 0.78f, 1.06f, 0.78f }, { 1.3f, 0.62f, 0.5f }, { 0.84f, 0.95f, 1.18f } };
		const glm::vec3 tint = txt && txt[3] < 5 ? tints[txt[3]] : glm::vec3(1.0f);
		m_air_tint += (tint - m_air_tint) * std::min(dt * 2.0f, 1.0f);
		m_outdoor += (outdoor - m_outdoor) * std::min(dt * 2.0f, 1.0f);

		// Perspective: the far rows come out narrower than the screen (and a zoom below 1 shrinks everything), so the
		// game must draw past its flat view. Its world draw culls against the view's RECT (+0x14), set only when the
		// view changes: widen it by what the camera needs at each corner (plus the lag margin), restore it when off.
		if (isVer(V_113c) && d2::game_view && *d2::game_view) {
			static uint8_t* last_view = nullptr;
			static glm::ivec4 orig, written;
			glm::ivec4* r = (glm::ivec4*)(*d2::game_view + 0x14);
			if (*d2::game_view != last_view || *r != written) {
				orig = *r;
				last_view = *d2::game_view;
			}
			glm::ivec4 want = orig;
			const glm::vec2 gs = glm::vec2(App.game.size);
			if (const PerspCam cam = perspCamera(gs); cam.p.x > 0.0f && level > 0) {
				const float m = (App.cam_life.active ? App.cam_life.lag.value : 0.0f) + 16.0f;
				glm::vec4 need(0.0f); // left, top, right, bottom (game px past the screen)
				for (const glm::vec2 c : { glm::vec2(0.0f), glm::vec2(gs.x, 0.0f), glm::vec2(0.0f, gs.y), gs }) {
					const glm::vec2 g = perspScreenToGround(c, cam);
					need = glm::max(need, glm::vec4(-g.x, -g.y, g.x - gs.x, g.y - gs.y));
				}
				const glm::ivec4 add = glm::ivec4(glm::min(need + m, glm::vec4(800.0f))); // ponytail: capped; rooms past ~800 px may not be loaded anyway
				want = orig + glm::ivec4(-add.x, -add.y, add.z, add.w);
			}
			*r = want;
			written = want;
		}
		m_weather_vertices = 0;
	}

	m_vertices_mod.count = 0;
	m_vertices_mod.ptr = m_vertices_mod.data[m_frame_index].data();

	m_ingame_push = false;
	m_ingame_submitted = 0;
	m_vertices_ingame.count = 0;
	m_vertices_ingame.ptr = m_vertices_ingame.data[m_frame_index].data();

	m_delay_push = false;
	m_vertices_late.count = 0;
	m_vertices_late.ptr = m_vertices_late.data[0].data();

	m_frame.vertex_count = 0;
	m_frame.drawcall_count = 0;

	App.game.draw_stage = DrawStage::World;
	modules::HDText::Instance().reset();
	modules::MotionPrediction::Instance().update();

	m_command_buffer[m_frame_index].pushCommand(CommandType::Begin);
}

void Context::bindDefaultFrameBuffer()
{
	FrameBuffer::unBind();
	glClearColor(0.0f, 0.0f, 0.0f, 1.0f);
	glClear(GL_COLOR_BUFFER_BIT);
}

void Context::presentFrame()
{
	flushVertices();
	setVertexFlagW(0);
	m_command_buffer[m_frame_index].pushCommand(CommandType::Submit);

	modules::HDText::Instance().update();

	if (m_vertices_mod.count) {
		m_command_buffer[m_frame_index].m_vertex_mod_count = m_vertices_mod.count;
		m_frame.drawcall_count++;
	}
	if (m_vertices_ingame.count)
		m_command_buffer[m_frame_index].m_vertex_mod_ingame_count = m_vertices_ingame.count;
	option::Menu::instance().check();

	ReleaseSemaphore(m_semaphore_cpu[m_frame_index], 1, NULL);
	m_frame_index = (m_frame_index + 1) % (App.frame_latency + 1);

	WaitForSingleObject(m_semaphore_gpu[m_frame_index], INFINITE);
	m_command_buffer[m_frame_index].reset();

	QueryPerformanceCounter(&m_frame.time);
	double cur_time = (double(m_frame.time.QuadPart) / m_frame.frequency);
	m_frame.frame_time = cur_time - m_frame.prev_time;
	m_frame.prev_time = cur_time;

	m_frame.frame_times.pop_front();
	m_frame.frame_times.push_back(m_frame.frame_time);
	std::deque<double>::iterator iter = m_frame.frame_times.begin() + (MAX_FRAMETIME_SAMPLE_COUNT - m_frame.frame_sample_count);
	m_frame.average_frame_time = std::reduce(iter, m_frame.frame_times.end()) / m_frame.frame_sample_count;
	m_frame.frame_sample_count += m_frame.frame_sample_count == MAX_FRAMETIME_SAMPLE_COUNT ? 0 : 1;
	m_frame.frame_count++;
}

void Context::setViewport(glm::ivec2 size, glm::ivec2 offset)
{
	static glm::ivec4 viewport_metrics = { 0, 0, 0, 0 };
	const auto metrics = glm::ivec4(size, offset);
	if (viewport_metrics == metrics)
		return;

	glViewport(offset.x, offset.y, size.x, size.y);
	viewport_metrics = metrics;
}

// Wall tiles cast like sprites, as upright cut-outs: every vertex drawn for the tile (captured in pushVertex) gets
// its own foot point on the wall's base line below it, so the shadow follows the art's alpha and real height. The
// base runs from the tile origin (bottom-left of its image) up-right for left walls, down to it for right walls
// (iso slope 1/2), lifted a little since wall art overhangs onto the floor. flags.w 22/23: left/right wall.
// ponytail: corners (7), pillars (12) and trees (14) don't cast.
void Context::addWallSegment(int orientation, glm::vec2 origin, float width)
{
	const bool left = orientation == 1 || orientation == 4 || orientation == 5 || orientation == 8;
	const bool right = orientation == 2 || orientation == 3 || orientation == 6 || orientation == 9;
	constexpr float LIFT = 4.0f;
	// 3D lighting: the drawn vertices get their ground line; corners, pillars and trees stand as upright cards.
	const bool card = orientation == 7 || orientation == 12 || orientation == 14;
	if (m_wall_vstart != SIZE_MAX && (left || right || card)) {
		Vertex* vb = m_vertices.data[m_frame_index].data();
		for (Vertex* v = vb + m_wall_vstart; v < m_vertices.ptr; v++) {
			const float x = glm::detail::toFloat32(v->position.x);
			const float base = origin.y - LIFT - (card ? 0.0f : (left ? x - origin.x : origin.x + width - x) * 0.5f);
			v->ground = { (int16_t)glm::clamp(base, -32000.0f, 32000.0f), (int16_t)(card ? 1 : (left ? 2 : 3)) };
		}
	}
	m_wall_vstart = SIZE_MAX;
	const size_t start = m_wall_start;
	m_wall_start = SIZE_MAX;
	if (start == SIZE_MAX)
		return;
	if (!left && !right) {
		m_casters.resize(start);
		return;
	}
	for (size_t i = start; i < m_casters.size(); i++) {
		Vertex& v = m_casters[i];
		const float x = glm::detail::toFloat32(v.position.x);
		const float base = origin.y - LIFT - (left ? x - origin.x : origin.x + width - x) * 0.5f;
		const glm::ivec2 foot = glm::clamp(glm::ivec2(glm::round(glm::vec2(x, base))) + 16384, 0, 65535);
		v.color2 = (uint32_t)foot.x | ((uint32_t)foot.y << 16);
		v.flags.w = left ? 22 : 23;
	}
}

void Context::pushVertex(const GlideVertex* vertex, glm::vec2 fix, glm::ivec2 offset)
{
	if (m_vertices.count >= MAX_VERTICES - 4)
		flushVertices();

	// Perspective: the game draws the cursor (and the item it holds) at the mouse position it was given, which is the
	// flat-layout point under the pointer; move it back under the real pointer.
	const glm::vec2 cshift = (App.game.draw_stage == DrawStage::Cursor || App.game.draw_stage == DrawStage::CursorItem) ? App.game.cursor_shift : glm::vec2(0.0f);
	m_vertices.ptr->position = {
		glm::detail::toFloat16(vertex->x - (float)offset.x + cshift.x),
		glm::detail::toFloat16(vertex->y - (float)offset.y + cshift.y),
	};
	m_vertices.ptr->tex_coord = {
		((float)((uint32_t)vertex->s >> m_vertex_params.tex_shift) + (float)m_vertex_params.offsets.x) / (512.0f + fix.x),
		((float)((uint32_t)vertex->t >> m_vertex_params.tex_shift) + (float)m_vertex_params.offsets.y) / (512.0f + fix.y),
	};
	m_vertices.ptr->color1 = vertex->pargb;
	m_vertices.ptr->color2 = m_vertex_params.color;
	m_vertices.ptr->tex_ids = m_vertex_params.tex_ids;
	if (App.game.screen == GameScreen::InGame && App.game.draw_stage == DrawStage::World) {
		// Additive sprites: missiles and character overlays are spells (5 skipped: weather; 6: objects such as torches and
		// water sheen, which only glow from bright cores). Unit-less ones are rain ripples on water: weather.
		int cls = d2::currently_drawing_weather_particles ? 5 : App.game.draw_class;
		m_weather_vertices += d2::currently_drawing_weather_particles ? 1 : 0;
		if (cls == 1 && (m_current_blend_index & 3) == 2)
			cls = !d2::currently_drawing_unit ? 5 : (d2::currently_drawing_unit->dwType == d2::UnitType::Object ? 6 : 1);
		m_vertices.ptr->tex_ids.y |= cls << 8;
		if (App.game.faded_wall)
			m_vertices.ptr->tex_ids.y |= 1 << 13;
	}
	m_vertices.ptr->tex_ids.y |= (m_current_blend_index & 3) << 11; // all stages: the shader keeps UI translucency
	m_vertices.ptr->flags = m_vertex_params.flags;
	m_vertices.ptr->interp = { 0, 0, 0, 0 };
	m_vertices.ptr->ground = { 0, 0 };
	m_vertices.ptr->motion = { 0, 0 };
	// Perspective needs every world vertex's ground line: roofs sit their roof height above it (kind 5); other unit
	// draws (spells, overlays, see-through sprites) stand on their unit's foot (kind 4; cards and walls set theirs below).
	if (App.persp.active && App.game.screen == GameScreen::InGame && App.game.draw_stage == DrawStage::World && !d2::currently_drawing_weather_particles) {
		if (App.game.draw_class == 7)
			m_vertices.ptr->ground = { (int16_t)glm::clamp(vertex->y - (float)offset.y + (float)App.game.roof_height, -32000.0f, 32000.0f), 5 };
		else if (App.game.anchor_valid && App.game.draw_class != 4)
			m_vertices.ptr->ground = { (int16_t)glm::clamp(App.game.draw_anchor.y - offset.y, -32000, 32000), 4 };
	}
	if (App.game.tile_animated && App.game.draw_class == 2 && App.game.screen == GameScreen::InGame && App.game.draw_stage == DrawStage::World)
		m_vertices.ptr->ground = { 0, 6 }; // water (or lava): a floor the lighting pass ripples
	if (App.game.anchor_valid && App.game.draw_class == 1 && !m_player_seen && d2::currently_drawing_unit && d2::currently_drawing_unit == d2::getPlayerUnit() &&
		App.game.screen == GameScreen::InGame && App.game.draw_stage == DrawStage::World) {
		m_player_foot = glm::vec2(App.game.draw_anchor - offset);
		m_player_seen = true;
	}
	if (App.game.anchor_valid && TEMPORAL() && App.game.screen == GameScreen::InGame && App.game.draw_stage == DrawStage::World) {
		const glm::vec2 m = glm::clamp(glm::round(App.game.draw_motion * 16.0f), -32000.0f, 32000.0f);
		m_vertices.ptr->motion = { (int16_t)m.x, (int16_t)m.y };
	}
	if (auto& ai = AnimInterp::Instance(); ai.cur) {
		const glm::vec2 raw = { vertex->x, vertex->y };
		ai.vertex(raw, { (float)((uint32_t)vertex->s >> m_vertex_params.tex_shift), (float)((uint32_t)vertex->t >> m_vertex_params.tex_shift) });
		if (ai.vp.active) {
			const glm::vec2 lp = glm::round(raw - ai.vp.prev_origin);
			m_vertices.ptr->interp = { (int16_t)ai.vp.slot1, (int16_t)(ai.vp.t * 10000.0f), (int16_t)glm::clamp(lp.x, -4096.0f, 4096.0f), (int16_t)glm::clamp(lp.y, -4096.0f, 4096.0f) };
		}
	}
	if (App.game.wall_orientation) {
		if (m_wall_vstart == SIZE_MAX)
			m_wall_vstart = m_vertices.ptr - m_vertices.data[m_frame_index].data();
		const glm::vec2 p = { vertex->x - (float)offset.x, vertex->y - (float)offset.y };
		App.game.wall_box = { glm::min(glm::vec2(App.game.wall_box), p), glm::max(glm::vec2(App.game.wall_box.z, App.game.wall_box.w), p) };
		if (App.shadows.active && m_casters.size() < 120000) {
			if (m_wall_start == SIZE_MAX)
				m_wall_start = m_casters.size();
			m_casters.push_back(*m_vertices.ptr); // foot points filled in by addWallSegment
		}
	}

	// Opaque unit/object sprites cast shadows; the foot point rides in color2 (unused by textured draws).
	if (App.game.anchor_valid && App.game.draw_class == 1 && !d2::currently_drawing_weather_particles && m_current_blend_index == 0 && m_vertex_params.flags.y != 1 &&
		App.game.screen == GameScreen::InGame && App.game.draw_stage == DrawStage::World)
		m_vertices.ptr->ground = { (int16_t)glm::clamp(App.game.draw_anchor.y - offset.y, -32000, 32000), 1 }; // upright card on its foot
	if (App.game.anchor_valid && App.game.draw_class == 1 && !d2::currently_drawing_weather_particles && m_current_blend_index == 0 && m_vertex_params.flags.y != 1 &&
		App.game.screen == GameScreen::InGame && App.game.draw_stage == DrawStage::World && (App.shadows.active || App.depth.active) && m_casters.size() < 120000) {
		m_casters.push_back(*m_vertices.ptr);
		const glm::ivec2 foot = glm::clamp(App.game.draw_anchor - offset + 16384, 0, 65535);
		m_casters.back().color2 = (uint32_t)foot.x | ((uint32_t)foot.y << 16);
	}

	m_vertices.ptr++;
	m_vertices.count++;
	m_frame.vertex_count++;
}

void Context::flushVertices()
{
	if (m_vertices.count == 0)
		return;

	m_command_buffer[m_frame_index].drawIndexed(m_vertices.start, m_vertices.count);

	m_vertices.start += m_vertices.count;
	m_vertices.count = 0;
	m_frame.drawcall_count++;
}

void Context::drawQuad(int8_t flag_x, int8_t flag_y, int16_t tex_id)
{
	static Vertex quad[4] = {
		{ { glm::detail::toFloat16(-1.0f), glm::detail::toFloat16(-1.0f) }, { 0.0f, 0.0f } },
		{ { glm::detail::toFloat16(+1.0f), glm::detail::toFloat16(-1.0f) }, { 1.0f, 0.0f } },
		{ { glm::detail::toFloat16(+1.0f), glm::detail::toFloat16(+1.0f) }, { 1.0f, 1.0f } },
		{ { glm::detail::toFloat16(-1.0f), glm::detail::toFloat16(+1.0f) }, { 0.0f, 1.0f } },
	};
	for (size_t i = 0; i < 4; i++) {
		quad[i].tex_ids = { tex_id, 0 };
		quad[i].flags = { flag_x, flag_y, 0, 0 };
	}

	glBufferSubData(GL_ARRAY_BUFFER, 0, sizeof(quad), &quad[0]);
	glDrawElements(GL_TRIANGLES, 6, GL_UNSIGNED_INT, 0);
}

void Context::pushObject(const std::unique_ptr<Object>& object)
{
	const auto vertices = object->getVertices();

	if (m_delay_push) {
		memcpy(m_vertices_late.ptr, vertices, sizeof(VertexMod) * 4);

		m_vertices_late.ptr += 4;
		m_vertices_late.count += 4;
	} else if (m_ingame_push) {
		memcpy(m_vertices_ingame.ptr, vertices, sizeof(VertexMod) * 4);

		m_vertices_ingame.ptr += 4;
		m_vertices_ingame.count += 4;
	} else {
		memcpy(m_vertices_mod.ptr, vertices, sizeof(VertexMod) * 4);

		m_vertices_mod.ptr += 4;
		m_vertices_mod.count += 4;
	}
	m_frame.vertex_count += 4;
}

void Context::flushInGameHD(bool hd_layer)
{
	if (m_vertices_ingame.count <= m_ingame_submitted)
		return;

	flushVertices();
	const uint32_t attachment = (hd_layer && useHDTextLayer()) ? 3 : 0;
	m_command_buffer[m_frame_index].drawModInGame(m_ingame_submitted, m_vertices_ingame.count - m_ingame_submitted, attachment);
	m_command_buffer[m_frame_index].pushCommand(CommandType::SetBlendState, m_current_blend_index);
	m_ingame_submitted = m_vertices_ingame.count;
	m_frame.drawcall_count++;
}

void Context::appendDelayedObjects()
{
	if (m_vertices_late.count == 0)
		return;

	memcpy(m_vertices_mod.ptr, m_vertices_late.data[0].data(), m_vertices_late.count * sizeof(VertexMod));

	m_vertices_mod.count += m_vertices_late.count;
	m_vertices_mod.ptr += m_vertices_late.count;

	m_delay_push = false;
	m_vertices_late.count = 0;
	m_vertices_late.ptr = m_vertices_late.data[0].data();
}

void Context::toggleVsync()
{
	wglSwapIntervalEXT(App.vsync);
	resetFileTime();
}

void Context::setFpsLimit(bool active, int max_fps)
{
	m_limiter.active = active;
	m_limiter.frame_len_ms = 1000.0f / max_fps;
	m_limiter.frame_len_ns = (uint64_t)(m_limiter.frame_len_ms * 10000);
	m_frame.frame_sample_count = 1;

	resetFileTime();
}

void Context::resetFileTime()
{
	FILETIME ft = { 0 };
	GetSystemTimeAsFileTime(&ft);
	memcpy(&m_limiter.due_time, &ft, sizeof(LARGE_INTEGER));
}

void Context::takeScreenShot()
{
	uint8_t* data = new GLubyte[App.viewport.size.x * App.viewport.size.y * 3];
	memset(data, 0, App.viewport.size.x * App.viewport.size.y * 3);

	glPixelStorei(GL_PACK_ALIGNMENT, 1);
	glReadPixels(App.viewport.offset.x, App.viewport.offset.y, App.viewport.size.x, App.viewport.size.y, GL_RGB, GL_UNSIGNED_BYTE, data);

	std::string file_name = helpers::saveScreenShot(data, App.viewport.size.x, App.viewport.size.y);
	delete[] data;
}

void Context::imguiInit()
{
	ImGui::CreateContext();
	ImGui_ImplWin32_Init(App.hwnd);
	ImGui_ImplOpenGL3_Init("#version 150");
}

void Context::imguiDestroy()
{
	ImGui_ImplOpenGL3_Shutdown();
	ImGui_ImplWin32_Shutdown();
	ImGui::DestroyContext();
}

void Context::imguiStartFrame()
{
	ImGui_ImplOpenGL3_NewFrame();
	ImGui_ImplWin32_NewFrame();
	ImGui::NewFrame();
}

void Context::imguiRender()
{
	ImGui::Render();
	ImGui_ImplOpenGL3_RenderDrawData(ImGui::GetDrawData());
}

void APIENTRY Context::debugMessageCallback(GLenum source, GLenum type, GLuint id, GLenum severity, GLsizei length, const GLchar* message, const void* data)
{
	const char* source_str;
	const char* severity_str;

	// clang-format off
	switch (type) {
		case GL_DEBUG_TYPE_ERROR: logTrace(C_RED, false, "\nError: "); break;
		case GL_DEBUG_TYPE_DEPRECATED_BEHAVIOR: logTrace(C_YELLOW, false, "\nDeprecated behavior: "); break;
		case GL_DEBUG_TYPE_UNDEFINED_BEHAVIOR: logTrace(C_YELLOW, false, "\nUndefined behavior: "); break;
		case GL_DEBUG_TYPE_PORTABILITY: logTrace(C_BLUE, false, "\nPortability: "); break;
		case GL_DEBUG_TYPE_PERFORMANCE: logTrace(C_BLUE, false, "\nPerformance: "); break;
		case GL_DEBUG_TYPE_MARKER: logTrace(C_MAGENTA, false, "\nMarker: "); break;
		case GL_DEBUG_TYPE_OTHER: logTrace(C_GRAY, false, "\nOther: "); break;
		default: logTrace(C_RED, false, "\nUnknown: ");
	}

	switch (source) {
		case GL_DEBUG_SOURCE_API: source_str = "Api"; break;
		case GL_DEBUG_SOURCE_WINDOW_SYSTEM: source_str = "Window system"; break;
		case GL_DEBUG_SOURCE_SHADER_COMPILER: source_str = "Shader compiler"; break;
		case GL_DEBUG_SOURCE_THIRD_PARTY: source_str = "Third party"; break;
		case GL_DEBUG_SOURCE_APPLICATION: source_str = "Application"; break;
		case GL_DEBUG_SOURCE_OTHER: source_str = "Other"; break;
		default: source_str = "Unknown";
	}

	switch (severity) {
		case GL_DEBUG_SEVERITY_HIGH: severity_str = "High"; break;
		case GL_DEBUG_SEVERITY_MEDIUM: severity_str = "Medium"; break;
		case GL_DEBUG_SEVERITY_LOW: severity_str = "Low"; break;
		case GL_DEBUG_SEVERITY_NOTIFICATION: severity_str = "Notification"; break;
		default: severity_str = "Unknown";
	}
	// clang-format on

	logTrace(C_WHITE, false, "[%u / %s]: ", id, severity_str);
	logTrace(C_GRAY, true, "%s", source_str);
	trace("%s", message);

	if (App.log)
		logFileWrite(0, "OpenGL: [%u / %s]: %s | %s", id, severity_str, source_str, message);
}

}