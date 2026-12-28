#include "pch.h"
#include "rt_bridge.h"

namespace d2gl::rtbridge {

static D2RTShared* s_sh = nullptr;
static HANDLE s_map = nullptr, s_go = nullptr, s_ack = nullptr, s_proc = nullptr;
static bool s_dead = false;
static std::string s_status = "Off";
static uint32_t s_frame = 0;

enum { OUTPUTS = D2RT_IMAGES - D2RT_INPUTS, STAGED = D2RT_INPUTS - D2RT_HEIGHT };
static struct { // the imported images of one generation
	uint32_t gen = 0;
	glm::uvec2 size = { 0, 0 }, fx = { 0, 0 }; // render size, effects size
	GLuint mem[D2RT_IMAGES] = {}, buf[D2RT_INPUTS] = {}, tex[OUTPUTS] = {}, sem = 0; // inputs: shared buffers, outputs: shared textures
	GLuint guides[3] = {}, guides_fbo = 0, flip_fbo = 0, out_fbo = 0;             // DLSS: our own depth, motion and upright colour
	GLuint staged[STAGED] = {}, staged_fbo[STAGED] = {}, shadow_fbo = 0;          // ray tracing: inputs at the effects size, the 3 masks
} s_img;

const char* status()
{
	if (s_sh && !s_dead && s_sh->message[0])
		s_status = s_sh->message;
	return s_status.c_str();
}

const char* rtStatus()
{
	if (s_dead || !s_sh)
		return status();
	if (!(s_sh->status & D2RT_OK_DEVICE))
		return "Starting...";
	return (s_sh->status & D2RT_OK_RT) ? "Running" : "Not available: needs a GPU and driver with DXR 1.1 (see d2rt.log)";
}

static void dropImages()
{
	if (s_img.gen) {
		glDeleteFramebuffers(1, &s_img.guides_fbo);
		glDeleteFramebuffers(1, &s_img.out_fbo);
		glDeleteFramebuffers(1, &s_img.flip_fbo);
		glDeleteFramebuffers(1, &s_img.shadow_fbo);
		glDeleteFramebuffers(STAGED, s_img.staged_fbo);
		glDeleteTextures(3, s_img.guides);
		glDeleteTextures(STAGED, s_img.staged);
		glDeleteTextures(OUTPUTS, s_img.tex);
		glDeleteBuffers(D2RT_INPUTS, s_img.buf);
		glDeleteMemoryObjectsEXT(D2RT_IMAGES, s_img.mem);
		glDeleteSemaphoresEXT(1, &s_img.sem);
	}
	s_img = {};
}

static void die(const char* why)
{
	s_dead = true;
	s_status = why;
	trace_log("d2rt: %s", why);
	if (s_sh)
		s_sh->quit = 1;
	dropImages();
}

static bool start()
{
	if (s_sh)
		return true;
	if (!GLEW_EXT_memory_object_win32 || !GLEW_EXT_semaphore_win32) {
		die("Unavailable: the OpenGL driver can't share images with D3D12");
		return false;
	}
	const DWORD pid = GetCurrentProcessId();
	char name[64];
	sprintf_s(name, "Local\\D2RT_%lu", pid);
	s_map = CreateFileMappingA(INVALID_HANDLE_VALUE, nullptr, PAGE_READWRITE, 0, sizeof(D2RTShared), name);
	s_sh = s_map ? (D2RTShared*)MapViewOfFile(s_map, FILE_MAP_ALL_ACCESS, 0, 0, sizeof(D2RTShared)) : nullptr;
	if (!s_sh) {
		die("Unavailable: no shared memory");
		return false;
	}
	memset(s_sh, 0, sizeof(D2RTShared));
	s_sh->magic = D2RT_MAGIC, s_sh->version = D2RT_VERSION, s_sh->game_pid = pid;
	GLubyte luid[8] = {};
	glGetUnsignedBytevEXT(GL_DEVICE_LUID_EXT, luid);
	memcpy(&s_sh->luid_low, luid, 4), memcpy(&s_sh->luid_high, luid + 4, 4);
	sprintf_s(name, "Local\\D2RT_%lu_go", pid);
	s_go = CreateEventA(nullptr, FALSE, FALSE, name);
	sprintf_s(name, "Local\\D2RT_%lu_ack", pid);
	s_ack = CreateEventA(nullptr, FALSE, FALSE, name);

	// Game.exe's DACL refuses OpenProcess, so the helper inherits a handle to us (and only that handle)
	HANDLE self = nullptr;
	DuplicateHandle(GetCurrentProcess(), GetCurrentProcess(), GetCurrentProcess(), &self, SYNCHRONIZE | PROCESS_DUP_HANDLE, TRUE, 0);
	SIZE_T attr_size = 0;
	InitializeProcThreadAttributeList(nullptr, 1, 0, &attr_size);
	std::vector<char> attr_buf(attr_size);
	STARTUPINFOEXA si = { { sizeof(si) } };
	si.lpAttributeList = (LPPROC_THREAD_ATTRIBUTE_LIST)attr_buf.data();
	InitializeProcThreadAttributeList(si.lpAttributeList, 1, 0, &attr_size);
	UpdateProcThreadAttribute(si.lpAttributeList, 0, PROC_THREAD_ATTRIBUTE_HANDLE_LIST, &self, sizeof(self), nullptr, nullptr);
	char cmd[64];
	sprintf_s(cmd, "d2rt.exe %lu %llu", pid, (unsigned long long)(uintptr_t)self);
	PROCESS_INFORMATION pi = {};
	const BOOL ok = CreateProcessA("d2rt.exe", cmd, nullptr, nullptr, TRUE, CREATE_NO_WINDOW | EXTENDED_STARTUPINFO_PRESENT, nullptr, nullptr, &si.StartupInfo, &pi);
	DeleteProcThreadAttributeList(si.lpAttributeList);
	CloseHandle(self);
	if (!ok) {
		die("Not installed: d2rt.exe is missing from the game folder");
		return false;
	}
	CloseHandle(pi.hThread);
	s_proc = pi.hProcess;
	s_status = "Starting...";
	trace_log("d2rt: started (pid %lu)", pi.dwProcessId);
	return true;
}

static glm::uvec2 sizeOf(int i) { return D2RT_IS_FX[i] ? s_img.fx : s_img.size; }

static bool importImages()
{
	dropImages();
	const uint32_t gen = s_sh->ready_gen;
	s_img.size = { s_sh->req_w, s_sh->req_h };
	s_img.fx = { std::max((uint32_t)s_sh->req_fx_w, 8u), std::max((uint32_t)s_sh->req_fx_h, 8u) };
	GLint bound = 0; // Texture's bind cache believes its own texture is in the active slot: put it back after
	glGetIntegerv(GL_TEXTURE_BINDING_2D, &bound);
	glCreateMemoryObjectsEXT(D2RT_IMAGES, s_img.mem);
	glGenBuffers(D2RT_INPUTS, s_img.buf);
	glGenTextures(OUTPUTS, s_img.tex);
	const GLenum out_fmt[OUTPUTS] = { GL_RGBA8, GL_RGBA8, GL_RGBA8, GL_RGBA8, GL_RGBA16F, GL_RGBA16F };
	for (int i = 0; i < D2RT_IMAGES; i++) {
		const HANDLE nt = (HANDLE)(uintptr_t)s_sh->handle[i];
		GLint dedicated = GL_TRUE;
		glMemoryObjectParameterivEXT(s_img.mem[i], GL_DEDICATED_MEMORY_OBJECT_EXT, &dedicated);
		glImportMemoryWin32HandleEXT(s_img.mem[i], s_sh->image_bytes[i], GL_HANDLE_TYPE_D3D12_RESOURCE_EXT, nt);
		if (const GLenum e = glGetError())
			trace_log("d2rt: import of image %d failed (gl error %x, %llu bytes)", i, e, (unsigned long long)s_sh->image_bytes[i]);
		CloseHandle(nt); // importing an NT handle doesn't take it over
		const glm::uvec2 s = sizeOf(i);
		if (i < D2RT_INPUTS) {
			glBindBuffer(GL_PIXEL_PACK_BUFFER, s_img.buf[i]);
			glBufferStorageMemEXT(GL_PIXEL_PACK_BUFFER, (GLsizeiptr)D2RT_PITCH(s.x, D2RT_BPP[i]) * s.y, s_img.mem[i], 0);
		} else {
			glBindTexture(GL_TEXTURE_2D, s_img.tex[i - D2RT_INPUTS]);
			glTexStorageMem2DEXT(GL_TEXTURE_2D, 1, out_fmt[i - D2RT_INPUTS], s.x, s.y, s_img.mem[i], 0);
			glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
			glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
			glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
			glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
		}
		if (const GLenum e = glGetError())
			trace_log("d2rt: storage of image %d failed (gl error %x)", i, e);
	}
	glBindBuffer(GL_PIXEL_PACK_BUFFER, 0);
	glGenTextures(3, s_img.guides);
	const GLenum gfmt[3] = { GL_R32F, GL_RG16F, GL_RGBA8 };
	for (int i = 0; i < 3; i++) {
		glBindTexture(GL_TEXTURE_2D, s_img.guides[i]);
		glTexStorage2D(GL_TEXTURE_2D, 1, gfmt[i], s_img.size.x, s_img.size.y);
	}
	glGenTextures(STAGED, s_img.staged);
	const GLenum sfmt[STAGED] = { GL_RG16F, GL_RGBA8, GL_RGBA8, GL_RGBA16F }; // height, albedo, scene, emission
	for (int i = 0; i < STAGED; i++) {
		glBindTexture(GL_TEXTURE_2D, s_img.staged[i]);
		glTexStorage2D(GL_TEXTURE_2D, 1, sfmt[i], s_img.fx.x, s_img.fx.y);
	}
	glBindTexture(GL_TEXTURE_2D, bound);
	glGenSemaphoresEXT(1, &s_img.sem);
	glImportSemaphoreWin32HandleEXT(s_img.sem, GL_HANDLE_TYPE_D3D12_FENCE_EXT, (HANDLE)(uintptr_t)s_sh->handle[D2RT_IMAGES]);
	CloseHandle((HANDLE)(uintptr_t)s_sh->handle[D2RT_IMAGES]);

	auto fbo = [](GLuint& id, std::initializer_list<GLuint> texs) {
		glGenFramebuffers(1, &id);
		glBindFramebuffer(GL_FRAMEBUFFER, id);
		GLenum i = 0;
		for (GLuint t : texs)
			glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0 + i++, GL_TEXTURE_2D, t, 0);
		return glCheckFramebufferStatus(GL_FRAMEBUFFER) == GL_FRAMEBUFFER_COMPLETE;
	};
	bool ok = fbo(s_img.guides_fbo, { s_img.guides[0], s_img.guides[1] });
	ok &= fbo(s_img.out_fbo, { s_img.tex[0] });
	ok &= fbo(s_img.flip_fbo, { s_img.guides[2] });
	ok &= fbo(s_img.shadow_fbo, { s_img.tex[1], s_img.tex[2], s_img.tex[3] });
	for (int i = 0; i < STAGED; i++)
		ok &= fbo(s_img.staged_fbo[i], { s_img.staged[i] });
	const GLenum err = glGetError();
	s_img.gen = gen;
	if (!ok || err != GL_NO_ERROR) {
		trace_log("d2rt: import failed (fbo %d, gl error %x)", ok, err);
		static int retries = 0; // ponytail: seen 2 in ~20 offline runs, cause unknown; a fresh set has always worked
		if (++retries > 3) {
			die("Unavailable: OpenGL could not import the helper's images");
			return false;
		}
		dropImages();
		s_sh->req_gen++; // ask for a fresh set
		SetEvent(s_go);
		return false;
	}
	trace_log("d2rt: images %ux%u, effects %ux%u imported (generation %u)", s_img.size.x, s_img.size.y, s_img.fx.x, s_img.fx.y, gen);
	return true;
}

// The helper runs and has images of these sizes, imported.
static bool ready(glm::uvec2 size, glm::uvec2 fx)
{
	if (s_dead || !start())
		return false;
	if (s_proc && WaitForSingleObject(s_proc, 0) == WAIT_OBJECT_0) {
		die("Stopped: the helper exited (see d2rt.log)");
		return false;
	}
	if (s_sh->req_w != size.x || s_sh->req_h != size.y || s_sh->req_fx_w != fx.x || s_sh->req_fx_h != fx.y) { // new size: ask
		s_sh->req_w = size.x, s_sh->req_h = size.y, s_sh->req_fx_w = fx.x, s_sh->req_fx_h = fx.y;
		s_sh->req_gen++;
		SetEvent(s_go);
		return false;
	}
	if (s_sh->ready_gen != s_sh->req_gen)
		return false;
	return s_img.gen == s_sh->ready_gen || importImages();
}

// Reads a picture into input buffer i (upright, from fbo's attachment 0).
static void readInto(int i, GLuint fbo, GLenum att, GLenum fmt, GLenum type)
{
	const glm::uvec2 s = sizeOf(i);
	glBindFramebuffer(GL_READ_FRAMEBUFFER, fbo);
	glReadBuffer(att);
	glPixelStorei(GL_PACK_ROW_LENGTH, D2RT_PITCH(s.x, D2RT_BPP[i]) / D2RT_BPP[i]);
	glPixelStorei(GL_PACK_ALIGNMENT, 4);
	glBindBuffer(GL_PIXEL_PACK_BUFFER, s_img.buf[i]);
	glReadPixels(0, 0, s.x, s.y, fmt, type, nullptr);
	glBindBuffer(GL_PIXEL_PACK_BUFFER, 0);
	glPixelStorei(GL_PACK_ROW_LENGTH, 0);
}

// Inputs [from, to) are written: the helper may read them once the GPU gets here. Returns the request's slot.
static D2RTFrame& begin(int from, int to)
{
	const uint32_t n = ++s_frame;
	GLuint64 v = 2ull * n - 1;
	glSemaphoreParameterui64vEXT(s_img.sem, GL_D3D12_FENCE_VALUE_EXT, &v);
	glSignalSemaphoreEXT(s_img.sem, to - from, s_img.buf + from, 0, nullptr, nullptr);
	glFlush();
	D2RTFrame& f = s_sh->slot[n % D2RT_SLOTS];
	f.frame = n;
	return f;
}

// Sends the request and waits for the helper to queue it; then OpenGL waits (on the GPU) for outputs [from, to).
static bool finish(uint32_t n, int from, int to)
{
	s_sh->submitted = n;
	SetEvent(s_go);
	// 250 ms per request, up to a minute while the helper says it's busy (creating DLSS, loading DLSS 5). The counter,
	// not the event, decides: a late answer can leave the event set.
	for (DWORD waited = 0; s_sh->acked != n;)
		if (WaitForSingleObject(s_ack, 250) == WAIT_TIMEOUT && (!s_sh->busy || (waited += 250) >= 60000 || WaitForSingleObject(s_proc, 0) == WAIT_OBJECT_0))
			break;
	if (s_sh->acked != n) {
		die("Stopped: the helper stopped answering (see d2rt.log)"); // ponytail: no GPU wait queued, so nothing hangs; re-enable restarts nothing this session
		return false;
	}
	GLuint64 v = 2ull * n;
	glSemaphoreParameterui64vEXT(s_img.sem, GL_D3D12_FENCE_VALUE_EXT, &v);
	GLenum lay[OUTPUTS];
	std::fill(lay, lay + OUTPUTS, (GLenum)GL_LAYOUT_GENERAL_EXT);
	glWaitSemaphoreEXT(s_img.sem, 0, nullptr, to - from, s_img.tex + (from - D2RT_INPUTS), lay);
	return true;
}

bool process(glm::uvec2 size, glm::uvec2 fx, GLuint color_fbo, GLuint target_fbo, const std::function<void()>& draw_guides, glm::vec2 jitter_px, bool reset)
{
	if (!ready(size, fx))
		return false;
	// inputs, upright (top row first, as D3D and the DLSS 5 model expect): guides drawn flipped by the shader, the colour
	// flipped by a blit, then each read into its shared buffer
	glBindFramebuffer(GL_FRAMEBUFFER, s_img.guides_fbo);
	const GLenum two[2] = { GL_COLOR_ATTACHMENT0, GL_COLOR_ATTACHMENT1 };
	glDrawBuffers(2, two);
	draw_guides();
	glBindFramebuffer(GL_READ_FRAMEBUFFER, color_fbo);
	glReadBuffer(GL_COLOR_ATTACHMENT0);
	glBindFramebuffer(GL_DRAW_FRAMEBUFFER, s_img.flip_fbo);
	glBlitFramebuffer(0, 0, size.x, size.y, 0, size.y, size.x, 0, GL_COLOR_BUFFER_BIT, GL_NEAREST);
	readInto(D2RT_COLOR, s_img.flip_fbo, GL_COLOR_ATTACHMENT0, GL_RGBA, GL_UNSIGNED_BYTE);
	readInto(D2RT_DEPTH, s_img.guides_fbo, GL_COLOR_ATTACHMENT0, GL_RED, GL_FLOAT);
	readInto(D2RT_MOTION, s_img.guides_fbo, GL_COLOR_ATTACHMENT1, GL_RG, GL_HALF_FLOAT);

	D2RTFrame& f = begin(D2RT_COLOR, D2RT_HEIGHT);
	f.kind = D2RT_PRESENT, f.width = size.x, f.height = size.y;
	f.jitter[0] = jitter_px.x, f.jitter[1] = -jitter_px.y; // y down
	f.reset = reset;
	f.dlss = App.dlss.mode.selected;
	f.dlss5 = App.dlss.nr;
	const auto& d = App.dlss;
	const float nr[9] = { d.nr_strength.value, d.nr_colour.value, d.nr_guard.value, (float)d.nr_style.selected, (float)d.nr_preset.selected,
		d.nr_intensity.value, d.nr_structure.value, d.nr_tone.value, (float)d.nr_scale.value };
	memcpy(f.nr, nr, sizeof nr);
	if (!finish(f.frame, D2RT_OUT, D2RT_OUT + 1))
		return false;

	glBindFramebuffer(GL_READ_FRAMEBUFFER, s_img.out_fbo);
	glReadBuffer(GL_COLOR_ATTACHMENT0);
	glBindFramebuffer(GL_DRAW_FRAMEBUFFER, target_fbo);
	glBlitFramebuffer(0, size.y, size.x, 0, 0, 0, size.x, size.y, GL_COLOR_BUFFER_BIT, GL_NEAREST); // back to OpenGL rows
	glBindFramebuffer(GL_FRAMEBUFFER, target_fbo); // alpha 1, as TAA writes it
	glColorMask(GL_FALSE, GL_FALSE, GL_FALSE, GL_TRUE);
	glClearColor(0.0f, 0.0f, 0.0f, 1.0f);
	glClear(GL_COLOR_BUFFER_BIT);
	glColorMask(GL_TRUE, GL_TRUE, GL_TRUE, GL_TRUE);
	return true;
}

bool rayTrace(glm::uvec2 size, glm::uvec2 fx, GLuint game_fbo, GLuint shadow_fbo, GLuint unit, const D2RTTrace& rt, bool reset)
{
	if (!ready(size, fx) || !(s_sh->status & D2RT_OK_RT))
		return false;
	// height (never mixed across edges), albedo, the game's image, emission: effects size, upright
	const struct { GLenum att, filter, fmt, type; } in[STAGED] = {
		{ GL_COLOR_ATTACHMENT6, GL_NEAREST, GL_RG, GL_HALF_FLOAT },
		{ GL_COLOR_ATTACHMENT4, GL_LINEAR, GL_RGBA, GL_UNSIGNED_BYTE },
		{ GL_COLOR_ATTACHMENT0, GL_LINEAR, GL_RGBA, GL_UNSIGNED_BYTE },
		{ GL_COLOR_ATTACHMENT5, GL_LINEAR, GL_RGBA, GL_HALF_FLOAT },
	};
	for (int i = 0; i < STAGED; i++) {
		glBindFramebuffer(GL_READ_FRAMEBUFFER, game_fbo);
		glReadBuffer(in[i].att);
		glBindFramebuffer(GL_DRAW_FRAMEBUFFER, s_img.staged_fbo[i]);
		glBlitFramebuffer(0, 0, size.x, size.y, 0, fx.y, fx.x, 0, GL_COLOR_BUFFER_BIT, in[i].filter);
		readInto(D2RT_HEIGHT + i, s_img.staged_fbo[i], GL_COLOR_ATTACHMENT0, in[i].fmt, in[i].type);
	}
	D2RTFrame& f = begin(D2RT_HEIGHT, D2RT_INPUTS);
	f.kind = D2RT_TRACE, f.width = fx.x, f.height = fx.y, f.reset = reset;
	f.rt = rt;
	if (!finish(f.frame, D2RT_SHADOW0, D2RT_IMAGES))
		return false;

	// shadow masks into the game's (back to OpenGL rows), where the lighting pass reads its own traced ones
	glBindFramebuffer(GL_READ_FRAMEBUFFER, s_img.shadow_fbo);
	glBindFramebuffer(GL_DRAW_FRAMEBUFFER, shadow_fbo);
	for (GLenum i = 0; i < 3 && (rt.effects & 1); i++) {
		glReadBuffer(GL_COLOR_ATTACHMENT0 + i);
		const GLenum db = GL_COLOR_ATTACHMENT0 + i;
		glDrawBuffers(1, &db);
		glBlitFramebuffer(0, fx.y, fx.x, 0, 0, 0, fx.x, fx.y, GL_COLOR_BUFFER_BIT, GL_NEAREST);
	}
	const GLenum three[3] = { GL_COLOR_ATTACHMENT0, GL_COLOR_ATTACHMENT1, GL_COLOR_ATTACHMENT2 };
	glDrawBuffers(3, three);
	// bounced light + AO and reflections: sampled straight from the shared textures (upright: the shader flips v)
	GLint active = 0;
	glGetIntegerv(GL_ACTIVE_TEXTURE, &active);
	glActiveTexture(GL_TEXTURE0 + unit);
	glBindTexture(GL_TEXTURE_2D, s_img.tex[D2RT_GI - D2RT_INPUTS]);
	glActiveTexture(GL_TEXTURE0 + unit + 1);
	glBindTexture(GL_TEXTURE_2D, s_img.tex[D2RT_REFL - D2RT_INPUTS]);
	glActiveTexture(active);
	return true;
}

}
