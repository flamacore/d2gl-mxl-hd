/*
	DLSS bridge (glide, HD-2D): the lit world goes to d2rt.exe (64-bit, NVIDIA NGX) on the same GPU and comes back
	anti-aliased. Protocol and helper: d2rt/ at the repo root.
*/
#pragma once
#include <functional>

namespace d2gl::rtbridge {

// Render thread, inside the TAA step. `draw_guides` draws the depth/motion pass (2 outputs) into the bound framebuffer.
// Reads `color_fbo` attachment 0, writes the result into `target_fbo` attachment 0 (both size x size). False: not this
// frame (helper starting, resizing, missing or dead); TAA runs instead.
bool process(glm::uvec2 size, GLuint color_fbo, GLuint target_fbo, const std::function<void()>& draw_guides, glm::vec2 jitter_px, bool reset);

const char* status(); // one line for the menu

}
