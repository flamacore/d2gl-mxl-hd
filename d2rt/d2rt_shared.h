/* d2rt: what glide3x.dll (32-bit OpenGL, in the game) and d2rt.exe (64-bit D3D12, NVIDIA NGX) share.
 *
 * NGX (DLSS) is 64-bit only and the game is 32-bit, so DLSS runs in a helper process on the same GPU. The helper
 * creates the images as shared D3D12 resources plus one shared fence, by name; the game imports them into OpenGL
 * (EXT_memory_object_win32 / EXT_semaphore_win32), so pictures never leave the GPU.
 *
 * Per frame N (lockstep): the game fills the inputs, signals the fence to 2N-1, writes slot N%4, bumps `submitted`
 * and sets the "go" event. The helper queues a GPU wait for 2N-1, its work and a signal of 2N, then writes `acked`
 * and sets the "ack" event. Only after the ack does the game queue its GPU wait for 2N and read the output.
 *
 * Images (row 0 = top, D3D convention; the game writes them flipped from OpenGL's bottom-up rows), render size:
 *   color  RGBA8   the lit world before the UI
 *   depth  R32F    0 near .. 1 far
 *   motion RG16F   render px from this pixel to where it was last frame
 *   out    RGBA8   the result
 * Images and fence: NT handles the helper duplicates into the game (imports by name mix the objects up). Shared memory: Local\D2RT_<pid>.
 *
 * MIT licence (see LICENSE in this folder). */
#pragma once
#include <stdint.h>

#define D2RT_MAGIC 0x54523244u // "D2RT"
#define D2RT_VERSION 1
#define D2RT_SLOTS 4

// color, depth, motion: shared buffers the game reads its pictures into (OpenGL writes to shared textures don't reach
// D3D12: compression). out: a shared texture the helper writes. All 4 bytes/px (RGBA8, R32F, RG16F, RGBA8), upright
// (top row first, as D3D and the DLSS 5 model expect): the game flips on the way out and back.
enum { D2RT_COLOR, D2RT_DEPTH, D2RT_MOTION, D2RT_OUT, D2RT_IMAGES };
#define D2RT_PITCH(w) ((((uint32_t)(w)) * 4u + 255u) & ~255u) // buffer row bytes

enum { // status bits from the helper
	D2RT_OK_DEVICE = 1, // D3D12 device on the game's GPU
	D2RT_OK_DLSS = 2,   // DLSS Super Resolution available (nvngx_dlss.dll)
	D2RT_OK_DLSS5 = 4,  // DLSS 5 model loaded (nvngx_dlssnr.dll, unofficial)
	D2RT_DEAD = 0x80000000u,
};

typedef struct {
	uint32_t frame;
	uint32_t width, height; // render size (= the images)
	float jitter[2];        // render px the projection moved this frame (x right, y down)
	uint32_t reset;         // history invalid (teleport, new area)
	uint32_t dlss;          // 0 off (copy), 1 DLAA
	uint32_t dlss5;         // 1: run the DLSS 5 model on the result
	float nr[9];            // DLSS 5: strength, colour, guard, style, preset, intensity, structure, tone, resolution %
} D2RTFrame;

typedef struct {
	uint32_t magic, version;
	uint32_t game_pid;
	uint32_t luid_low, luid_high; // the game's GPU (OpenGL DEVICE_LUID)
	volatile uint32_t quit;      // game -> helper: exit now

	volatile uint32_t req_gen, req_w, req_h; // game asks for images of this size
	volatile uint32_t ready_gen;            // helper made them (names carry the generation)
	uint64_t image_bytes[D2RT_IMAGES];      // allocation sizes, for the OpenGL import
	uint64_t handle[D2RT_IMAGES + 1];       // the images, then the fence: NT handles in the game process (it closes them)

	volatile uint32_t status; // D2RT_OK_* bits
	char message[256];        // one line for the menu

	volatile uint32_t submitted, acked;
	volatile uint32_t busy;                  // helper is in a slow one-off step (creating DLSS, loading the DLSS 5 model): the game waits longer
	D2RTFrame slot[D2RT_SLOTS];
} D2RTShared;
