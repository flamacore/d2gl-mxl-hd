/* d2rt: what glide3x.dll (32-bit OpenGL, in the game) and d2rt.exe (64-bit D3D12: NVIDIA NGX, DXR) share.
 *
 * DLSS (NGX) is 64-bit only and the game is 32-bit, so DLSS and ray tracing run in a helper process on the same GPU.
 * The helper creates the images as shared D3D12 resources plus one shared fence and duplicates their NT handles into
 * the game (importing by name mixed the objects up); the game imports them into OpenGL (EXT_memory_object_win32 /
 * EXT_semaphore_win32), so pictures never leave the GPU.
 *
 * Request N (lockstep, one at a time): the game fills the inputs, signals the fence to 2N-1, writes slot N%4, bumps
 * `submitted` and sets the "go" event. The helper queues a GPU wait for 2N-1, its work and a signal of 2N, then writes
 * `acked` and sets the "ack" event. Only after the ack does the game queue its GPU wait for 2N and read the outputs.
 * Two kinds of request per frame: D2RT_TRACE (ray tracing, before the game's lighting pass) and D2RT_PRESENT (DLSS,
 * on the lit world).
 *
 * Images: inputs are shared buffers the game reads its pictures into (OpenGL writes to shared textures don't reach
 * D3D12), outputs shared textures the helper writes. Rows upright (top row first, as D3D and the DLSS 5 model
 * expect): the game flips on the way out and back. Shared memory: Local\D2RT_<pid>.
 *
 * MIT licence (see LICENSE in this folder). */
#pragma once
#include <stdint.h>

#define D2RT_MAGIC 0x54523244u // "D2RT"
#define D2RT_VERSION 2
#define D2RT_SLOTS 4
#define D2RT_LIGHTS 48

enum {
	// inputs (buffers)
	D2RT_COLOR,  // RGBA8   render size: the lit world before the UI
	D2RT_DEPTH,  // R32F    render size: 0 near .. 1 far
	D2RT_MOTION, // RG16F   render size: render px from this pixel to where it was last frame (y down)
	D2RT_HEIGHT, // RG16F   fx size: height above the ground (game px), kind (0 floor, 1 card, 2/3 left/right wall, <0 water)
	D2RT_ALBEDO, // RGBA8   fx size: unlit surface colour
	D2RT_SCENE,  // RGBA8   fx size: the game's own image (its lighting)
	D2RT_EMIT,   // RGBA16F fx size: rgb glow, a surface tag (1 floor, 0.5 wall, 0.2 sprite, 0 glow)
	D2RT_INPUTS,
	// outputs (textures)
	D2RT_OUT = D2RT_INPUTS, // RGBA8 render size: DLSS result
	D2RT_SHADOW0,           // RGBA8 fx size: occlusion of shadowed lights 0..3
	D2RT_SHADOW1,           //                lights 4..7
	D2RT_SHADOW2,           //                lights 8..11
	D2RT_GI,                // RGBA16F fx size: rgb bounced light, a ambient occlusion
	D2RT_REFL,              // RGBA16F fx size: rgb reflected light, a how much was hit
	D2RT_IMAGES
};
static const uint8_t D2RT_BPP[D2RT_IMAGES] = { 4, 4, 4, 4, 4, 4, 8, 4, 4, 4, 4, 8, 8 }; // bytes per pixel
static const uint8_t D2RT_IS_FX[D2RT_IMAGES] = { 0, 0, 0, 1, 1, 1, 1, 0, 1, 1, 1, 1, 1 }; // at the effects size
#define D2RT_PITCH(w, bpp) ((((uint32_t)(w)) * (uint32_t)(bpp) + 255u) & ~255u) // input buffer row bytes

enum { // status bits from the helper
	D2RT_OK_DEVICE = 1, // D3D12 device on the game's GPU
	D2RT_OK_DLSS = 2,   // DLSS Super Resolution available (nvngx_dlss.dll)
	D2RT_OK_DLSS5 = 4,  // DLSS 5 model loaded (nvngx_dlssnr.dll, unofficial)
	D2RT_OK_RT = 8,     // DXR inline ray queries available
	D2RT_DEAD = 0x80000000u,
};

enum { D2RT_PRESENT, D2RT_TRACE };

typedef struct { // D2RT_TRACE: the game's fake 3D (see lighting.glsl: worldPos, orthoToPersp) and its lights
	float game[2];        // game size (px)
	float persp[4], perspk[4]; // u_Persp, u_PerspK (perspective camera; persp[0] = 0: off)
	float shift[2];       // game px the world scrolled since the last trace (x right, y up)
	float darkness;       // u_Lighting.z: how much the game's own image is darkened
	float intensity;      // u_Lighting.x
	int32_t lights, shadowed; // light count, the first `shadowed` (<= 12) get traced shadows
	float light_size;     // game px: soft shadows
	float reach2;         // shadows out to reach^2 light radii (as lighting.glsl)
	uint32_t effects;     // bits: 1 shadows, 2 AO, 4 GI, 8 reflections
	float ao_radius;      // game px
	float gi_reach;       // game px
	float refl_length;    // game px
	float gloss;          // 0 mirror .. 1 rough (reflection rays spread)
	int32_t ao_rays, gi_rays, shadow_rays;
	float temporal;       // weight of each new frame (1: no history)
	float detail;         // grid cell size in effects px (1, 2 or 4)
	float light_pos[D2RT_LIGHTS][4];    // xy flat layout (game px, y up), z radius, w strength
	float light_color[D2RT_LIGHTS][4];  // rgb, w shadow fade
	float light_height[D2RT_LIGHTS];    // game px above its ground point
} D2RTTrace;

typedef struct {
	uint32_t frame;
	uint32_t kind;          // D2RT_PRESENT or D2RT_TRACE
	uint32_t width, height; // images of this request (render or effects size)
	uint32_t reset;         // history invalid (teleport, new area)
	// D2RT_PRESENT
	float jitter[2];        // render px the projection moved this frame (x right, y down)
	uint32_t dlss;          // 0 off (copy), 1 DLAA
	uint32_t dlss5;         // 1: run the DLSS 5 model on the result
	float nr[9];            // DLSS 5: strength, colour, guard, style, preset, intensity, structure, tone, resolution %
	// D2RT_TRACE
	D2RTTrace rt;
} D2RTFrame;

typedef struct {
	uint32_t magic, version;
	uint32_t game_pid;
	uint32_t luid_low, luid_high; // the game's GPU (OpenGL DEVICE_LUID)
	volatile uint32_t quit;      // game -> helper: exit now

	volatile uint32_t req_gen, req_w, req_h, req_fx_w, req_fx_h; // game asks for images of these sizes
	volatile uint32_t ready_gen;            // helper made them
	uint64_t image_bytes[D2RT_IMAGES];      // allocation sizes, for the OpenGL import
	uint64_t handle[D2RT_IMAGES + 1];       // the images, then the fence: NT handles in the game process (it closes them)

	volatile uint32_t status; // D2RT_OK_* bits
	char message[256];        // one line for the menu

	volatile uint32_t submitted, acked;
	volatile uint32_t busy;   // helper is in a slow one-off step (creating DLSS, loading the DLSS 5 model): the game waits longer
	D2RTFrame slot[D2RT_SLOTS];
} D2RTShared;
