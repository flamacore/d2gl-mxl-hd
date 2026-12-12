#include "pch.h"
#include "rt_bridge.h"
#include "../../../d2rt/d2rt_shared.h"

namespace d2gl::rtbridge {

static D2RTShared* s_sh = nullptr;
static HANDLE s_map = nullptr, s_go = nullptr, s_ack = nullptr, s_proc = nullptr;
static bool s_dead = false;
static std::string s_status = "Off";
static uint32_t s_frame = 0;

static struct { // the imported images of one generation
	uint32_t gen = 0;
	glm::uvec2 size = { 0, 0 };
	GLuint mem[D2RT_IMAGES] = {}, buf[D2RT_OUT] = {}, out = 0, sem = 0; // inputs: shared buffers, out: shared texture
	GLuint guides[3] = {}, guides_fbo = 0, flip_fbo = 0, out_fbo = 0;    // our own depth, motion and upright colour
} s_img;

const char* status()
{
	if (s_sh && !s_dead && s_sh->message[0])
		s_status = s_sh->message;
	return s_status.c_str();
}

static void dropImages()
{
	if (s_img.gen) {
		glDeleteFramebuffers(1, &s_img.guides_fbo);
		glDeleteFramebuffers(1, &s_img.out_fbo);
		glDeleteFramebuffers(1, &s_img.flip_fbo);
		glDeleteTextures(3, s_img.guides);
		glDeleteTextures(1, &s_img.out);
		glDeleteBuffers(D2RT_OUT, s_img.buf);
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

	char cmd[64];
	sprintf_s(cmd, "d2rt.exe %lu", pid);
	STARTUPINFOA si = { sizeof(si) };
	PROCESS_INFORMATION pi = {};
	if (!CreateProcessA("d2rt.exe", cmd, nullptr, nullptr, FALSE, CREATE_NO_WINDOW, nullptr, nullptr, &si, &pi)) {
		die("Not installed: d2rt.exe is missing from the game folder");
		return false;
	}
	CloseHandle(pi.hThread);
	s_proc = pi.hProcess;
	s_status = "Starting...";
	trace_log("d2rt: started (pid %lu)", pi.dwProcessId);
	return true;
}

static bool importImages()
{
	dropImages();
	const uint32_t gen = s_sh->ready_gen, w = s_sh->req_w, h = s_sh->req_h;
	glCreateMemoryObjectsEXT(D2RT_IMAGES, s_img.mem);
	glGenBuffers(D2RT_OUT, s_img.buf);
	for (int i = 0; i < D2RT_IMAGES; i++) {
		const HANDLE nt = (HANDLE)(uintptr_t)s_sh->handle[i];
		GLint dedicated = GL_TRUE;
		glMemoryObjectParameterivEXT(s_img.mem[i], GL_DEDICATED_MEMORY_OBJECT_EXT, &dedicated);
		glImportMemoryWin32HandleEXT(s_img.mem[i], s_sh->image_bytes[i], GL_HANDLE_TYPE_D3D12_RESOURCE_EXT, nt);
		if (const GLenum e = glGetError())
			trace_log("d2rt: import of image %d failed (gl error %x, %llu bytes)", i, e, (unsigned long long)s_sh->image_bytes[i]);
		CloseHandle(nt); // importing an NT handle doesn't take it over
		if (i < D2RT_OUT) {
			glBindBuffer(GL_PIXEL_PACK_BUFFER, s_img.buf[i]);
			glBufferStorageMemEXT(GL_PIXEL_PACK_BUFFER, (GLsizeiptr)D2RT_PITCH(w) * h, s_img.mem[i], 0);
			if (const GLenum e = glGetError())
				trace_log("d2rt: storage of image %d failed (gl error %x)", i, e);
		}
	}
	glBindBuffer(GL_PIXEL_PACK_BUFFER, 0);
	GLint bound = 0; // Texture's bind cache believes its own texture is in the active slot: put it back after
	glGetIntegerv(GL_TEXTURE_BINDING_2D, &bound);
	glGenTextures(1, &s_img.out);
	glBindTexture(GL_TEXTURE_2D, s_img.out);
	glTexStorageMem2DEXT(GL_TEXTURE_2D, 1, GL_RGBA8, w, h, s_img.mem[D2RT_OUT], 0);
	glGenTextures(3, s_img.guides);
	const GLenum gfmt[3] = { GL_R32F, GL_RG16F, GL_RGBA8 };
	for (int i = 0; i < 3; i++) {
		glBindTexture(GL_TEXTURE_2D, s_img.guides[i]);
		glTexStorage2D(GL_TEXTURE_2D, 1, gfmt[i], w, h);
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
	ok &= fbo(s_img.out_fbo, { s_img.out });
	ok &= fbo(s_img.flip_fbo, { s_img.guides[2] });
	const GLenum err = glGetError();
	s_img.gen = gen;
	s_img.size = { w, h };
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
	trace_log("d2rt: images %ux%u imported (generation %u)", w, h, gen);
	return true;
}

bool process(glm::uvec2 size, GLuint color_fbo, GLuint target_fbo, const std::function<void()>& draw_guides, glm::vec2 jitter_px, bool reset)
{
	if (s_dead || !start())
		return false;
	if (s_proc && WaitForSingleObject(s_proc, 0) == WAIT_OBJECT_0) {
		die("Stopped: the helper exited (see d2rt.log)");
		return false;
	}
	if (s_sh->req_w != size.x || s_sh->req_h != size.y) { // new size: ask, keep TAA until it's there
		s_sh->req_w = size.x, s_sh->req_h = size.y;
		s_sh->req_gen++;
		SetEvent(s_go);
		return false;
	}
	if (s_sh->ready_gen != s_sh->req_gen)
		return false;
	if (s_img.gen != s_sh->ready_gen && !importImages())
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
	glPixelStorei(GL_PACK_ROW_LENGTH, D2RT_PITCH(size.x) / 4);
	glPixelStorei(GL_PACK_ALIGNMENT, 4);
	const struct { GLuint fbo; GLenum att, fmt, type; } reads[D2RT_OUT] = {
		{ s_img.flip_fbo, GL_COLOR_ATTACHMENT0, GL_RGBA, GL_UNSIGNED_BYTE },
		{ s_img.guides_fbo, GL_COLOR_ATTACHMENT0, GL_RED, GL_FLOAT },
		{ s_img.guides_fbo, GL_COLOR_ATTACHMENT1, GL_RG, GL_HALF_FLOAT },
	};
	for (int i = 0; i < D2RT_OUT; i++) {
		glBindFramebuffer(GL_READ_FRAMEBUFFER, reads[i].fbo);
		glReadBuffer(reads[i].att);
		glBindBuffer(GL_PIXEL_PACK_BUFFER, s_img.buf[i]);
		glReadPixels(0, 0, size.x, size.y, reads[i].fmt, reads[i].type, nullptr);
	}
	glBindBuffer(GL_PIXEL_PACK_BUFFER, 0);
	glPixelStorei(GL_PACK_ROW_LENGTH, 0);

	const uint32_t n = ++s_frame;
	GLuint64 v = 2ull * n - 1;
	glSemaphoreParameterui64vEXT(s_img.sem, GL_D3D12_FENCE_VALUE_EXT, &v);
	glSignalSemaphoreEXT(s_img.sem, D2RT_OUT, s_img.buf, 0, nullptr, nullptr);
	glFlush();

	D2RTFrame& f = s_sh->slot[n % D2RT_SLOTS];
	f.frame = n, f.width = size.x, f.height = size.y;
	f.jitter[0] = jitter_px.x, f.jitter[1] = -jitter_px.y; // y down
	f.reset = reset;
	f.dlss = App.dlss.mode.selected;
	f.dlss5 = App.dlss.nr;
	const auto& d = App.dlss;
	const float nr[9] = { d.nr_strength.value, d.nr_colour.value, d.nr_guard.value, (float)d.nr_style.selected, (float)d.nr_preset.selected,
		d.nr_intensity.value, d.nr_structure.value, d.nr_tone.value, (float)d.nr_scale.value };
	memcpy(f.nr, nr, sizeof nr);
	s_sh->submitted = n;
	SetEvent(s_go);
	// 250 ms per frame, up to a minute while the helper says it's busy (creating DLSS, loading DLSS 5). The counter, not
	// the event, decides: a late answer can leave the event set.
	for (DWORD waited = 0; s_sh->acked != n;)
		if (WaitForSingleObject(s_ack, 250) == WAIT_TIMEOUT && (!s_sh->busy || (waited += 250) >= 60000 || WaitForSingleObject(s_proc, 0) == WAIT_OBJECT_0))
			break;
	if (s_sh->acked != n) {
		die("Stopped: the helper stopped answering (see d2rt.log)"); // ponytail: no GPU wait queued, so nothing hangs; re-enable restarts nothing this session
		return false;
	}

	v = 2ull * n;
	glSemaphoreParameterui64vEXT(s_img.sem, GL_D3D12_FENCE_VALUE_EXT, &v);
	GLenum out_lay = GL_LAYOUT_GENERAL_EXT;
	glWaitSemaphoreEXT(s_img.sem, 0, nullptr, 1, &s_img.out, &out_lay);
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

}
