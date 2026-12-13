/*
	Bridge to d2rt.exe (64-bit D3D12 helper on the same GPU, glide + HD-2D): ray-traced lighting before the lighting
	pass, NVIDIA DLSS on the lit world. Protocol and helper: d2rt/ at the repo root.
*/
#pragma once
#include <functional>
#include "../../../d2rt/d2rt_shared.h"

namespace d2gl::rtbridge {

// Render thread, inside the TAA step. `draw_guides` draws the depth/motion pass (2 outputs) into the bound framebuffer.
// Reads `color_fbo` attachment 0, writes the result into `target_fbo` attachment 0 (both size x size). False: not this
// frame (helper starting, resizing, missing or dead); TAA runs instead.
bool process(glm::uvec2 size, glm::uvec2 fx, GLuint color_fbo, GLuint target_fbo, const std::function<void()>& draw_guides, glm::vec2 jitter_px, bool reset);

// Render thread, before the lighting pass. Reads the game framebuffer (size; height, albedo, scene, emission) at the
// effects size fx, traces, writes the shadow masks into `shadow_fbo` (3 attachments, fx) and binds bounced light + AO
// and reflections (upright) to texture units `unit` and `unit` + 1. Framebuffer bindings are left changed. False: not
// this frame.
bool rayTrace(glm::uvec2 size, glm::uvec2 fx, GLuint game_fbo, GLuint shadow_fbo, GLuint unit, const D2RTTrace& rt, bool reset);

const char* status(); // one line for the menu
const char* rtStatus(); // one line for the menu's ray tracing section

}
