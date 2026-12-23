#include <cstdarg>
/* d2rt.exe: 64-bit DLSS and ray tracing helper for D2GL HD-2D (see d2rt_shared.h for the protocol).
 *
 * glide3x.dll starts it from the game folder with the game's process id. It works on images the game shares with it:
 * - ray tracing (DXR 1.1 inline ray queries, rt.hlsl): shadows, ambient occlusion, bounced light and reflections
 *   traced against the game's height buffer, before the game's lighting pass;
 * - DLSS Super Resolution (DLAA: anti-aliasing at the render size) on the lit world, then optionally the unofficial
 *   DLSS 5 neural rendering model. Needs NVIDIA's DLLs next to it, supplied by the player: nvngx_dlss.dll (DLSS) and
 *   nvngx_dlssnr.dll (DLSS 5, RTX 50 officially).
 * Logs to d2rt.log.
 *
 * MIT licence (see LICENSE in this folder). */
#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>
#include <shellapi.h>
#include <d3d12.h>
#include <dxgi1_6.h>
#include <d3dcompiler.h>
#include <wrl/client.h>
#include <algorithm>
#include <cstdio>
#include <cstring>
#include "nvsdk_ngx_helpers.h" // NVIDIA DLSS SDK (include dir + nvsdk_ngx_s.lib on the build line)
#include "nvsdk_ngx_helpers_d3d.h"
#include "d2rt_shared.h"
#include "rt_grid.h" // rt.hlsl compiled by build.bat (dxc)
#include "rt_trace.h"
#include "rt_resolve.h"
#pragma comment(lib, "d3d12.lib")
#pragma comment(lib, "dxgi.lib")
#pragma comment(lib, "d3dcompiler.lib")
using Microsoft::WRL::ComPtr;

static FILE* g_log;
static void logf(const char* fmt, ...)
{
	va_list a;
	va_start(a, fmt);
	vfprintf(g_log, fmt, a);
	va_end(a);
	fflush(g_log);
}
static void fail(const char* what, HRESULT hr)
{
	logf("FATAL %s hr=%08lx\n", what, (unsigned long)hr);
	ExitProcess(1);
}
#define CHECK(x) do { HRESULT hr_ = (x); if (FAILED(hr_)) fail(#x, hr_); } while (0)

static D2RTShared* sh;
static uint32_t pid;
static void status(uint32_t bits, const char* msg)
{
	sh->status = bits;
	strncpy_s(sh->message, msg, _TRUNCATE);
	logf("status: %s\n", msg);
}
struct Busy { // around slow one-off steps, so the game waits for this frame's answer instead of giving up
	Busy() { sh->busy = 1; }
	~Busy() { sh->busy = 0; }
};
static void note(const char* fmt, ...) // a line for the game's menu (and the log); keeps the status bits
{
	char msg[256];
	va_list a;
	va_start(a, fmt);
	vsnprintf(msg, sizeof msg, fmt, a);
	va_end(a);
	status(sh->status, msg);
}

// ---------------------------------------------------------------- D3D12
static ComPtr<ID3D12Device> dev;
static ComPtr<ID3D12CommandQueue> queue;
static const UINT FRAMES = 3;
static ComPtr<ID3D12CommandAllocator> alloc[FRAMES];
static uint64_t alloc_done[FRAMES]; // fence value that frees it
static ComPtr<ID3D12GraphicsCommandList> cl;
static ComPtr<ID3D12DescriptorHeap> srvHeap, rtvHeap;
static UINT srvInc, rtvInc;
static HANDLE fenceEvent;

static ComPtr<ID3D12Resource> img[D2RT_IMAGES], src[D2RT_INPUTS]; // src: the shared input buffers, copied into img each frame
static ComPtr<ID3D12Fence> fence;
static UINT W, H, FW, FH; // render size, effects size
static uint32_t gen;

static void transition(ID3D12Resource* r, D3D12_RESOURCE_STATES a, D3D12_RESOURCE_STATES b)
{
	if (a == b)
		return;
	D3D12_RESOURCE_BARRIER br{};
	br.Transition = { r, D3D12_RESOURCE_BARRIER_ALL_SUBRESOURCES, a, b };
	cl->ResourceBarrier(1, &br);
}
static void uav_barrier(ID3D12Resource* r) // nullptr: all UAV writes
{
	D3D12_RESOURCE_BARRIER br{};
	br.Type = D3D12_RESOURCE_BARRIER_TYPE_UAV;
	br.UAV.pResource = r;
	cl->ResourceBarrier(1, &br);
}
static ComPtr<ID3D12Resource> texture2d(UINT w, UINT h, DXGI_FORMAT f, D3D12_RESOURCE_STATES s, D3D12_RESOURCE_FLAGS flags, bool shared = false)
{
	D3D12_HEAP_PROPERTIES hp{ D3D12_HEAP_TYPE_DEFAULT };
	D3D12_RESOURCE_DESC rd{};
	rd.Dimension = D3D12_RESOURCE_DIMENSION_TEXTURE2D;
	rd.Width = w, rd.Height = h, rd.DepthOrArraySize = 1, rd.MipLevels = 1, rd.Format = f, rd.SampleDesc.Count = 1, rd.Flags = flags;
	ComPtr<ID3D12Resource> r;
	CHECK(dev->CreateCommittedResource(&hp, shared ? D3D12_HEAP_FLAG_SHARED : D3D12_HEAP_FLAG_NONE, &rd, s, nullptr, IID_PPV_ARGS(&r)));
	return r;
}
static ComPtr<ID3D12Resource> buffer(UINT64 size, D3D12_HEAP_TYPE heap, D3D12_RESOURCE_STATES s, D3D12_RESOURCE_FLAGS flags = D3D12_RESOURCE_FLAG_NONE)
{
	D3D12_HEAP_PROPERTIES hp{ heap };
	D3D12_RESOURCE_DESC bd{};
	bd.Dimension = D3D12_RESOURCE_DIMENSION_BUFFER, bd.Width = std::max<UINT64>(size, 256), bd.Height = 1, bd.DepthOrArraySize = 1, bd.MipLevels = 1;
	bd.SampleDesc.Count = 1, bd.Layout = D3D12_TEXTURE_LAYOUT_ROW_MAJOR, bd.Flags = flags;
	ComPtr<ID3D12Resource> r;
	CHECK(dev->CreateCommittedResource(&hp, D3D12_HEAP_FLAG_NONE, &bd, s, nullptr, IID_PPV_ARGS(&r)));
	return r;
}
static D3D12_GPU_DESCRIPTOR_HANDLE gpu_desc(UINT i)
{
	auto h = srvHeap->GetGPUDescriptorHandleForHeapStart();
	h.ptr += (UINT64)i * srvInc;
	return h;
}
static void make_srv(ID3D12Resource* r, UINT i, DXGI_FORMAT f)
{
	D3D12_SHADER_RESOURCE_VIEW_DESC d{};
	d.Format = f, d.ViewDimension = D3D12_SRV_DIMENSION_TEXTURE2D, d.Shader4ComponentMapping = D3D12_DEFAULT_SHADER_4_COMPONENT_MAPPING, d.Texture2D.MipLevels = 1;
	auto h = srvHeap->GetCPUDescriptorHandleForHeapStart();
	h.ptr += (UINT64)i * srvInc;
	dev->CreateShaderResourceView(r, &d, h);
}
static void make_uav(ID3D12Resource* r, UINT i)
{
	D3D12_UNORDERED_ACCESS_VIEW_DESC d{};
	d.Format = r->GetDesc().Format, d.ViewDimension = D3D12_UAV_DIMENSION_TEXTURE2D;
	auto h = srvHeap->GetCPUDescriptorHandleForHeapStart();
	h.ptr += (UINT64)i * srvInc;
	dev->CreateUnorderedAccessView(r, nullptr, &d, h);
}
static D3D12_CPU_DESCRIPTOR_HANDLE rtv(UINT i)
{
	auto h = rtvHeap->GetCPUDescriptorHandleForHeapStart();
	h.ptr += (UINT64)i * rtvInc;
	return h;
}
static void wait_fence(uint64_t v)
{
	if (fence && fence->GetCompletedValue() < v) {
		fence->SetEventOnCompletion(v, fenceEvent);
		if (WaitForSingleObject(fenceEvent, 2000) == WAIT_TIMEOUT)
			logf("warning: GPU wait for %llu timed out\n", (unsigned long long)v);
	}
}
static void gpu_flush() // everything queued so far is done (before releasing NGX features or images)
{
	ComPtr<ID3D12Fence> f;
	CHECK(dev->CreateFence(0, D3D12_FENCE_FLAG_NONE, IID_PPV_ARGS(&f)));
	queue->Signal(f.Get(), 1);
	f->SetEventOnCompletion(1, fenceEvent);
	WaitForSingleObject(fenceEvent, 5000);
}

static void init_device()
{
	ComPtr<IDXGIFactory4> fac;
	CHECK(CreateDXGIFactory2(0, IID_PPV_ARGS(&fac)));
	ComPtr<IDXGIAdapter1> ad;
	LUID luid{ sh->luid_low, (LONG)sh->luid_high };
	if (FAILED(fac->EnumAdapterByLuid(luid, IID_PPV_ARGS(&ad)))) {
		logf("adapter by LUID failed, using the default one\n");
		ad.Reset();
	}
	CHECK(D3D12CreateDevice(ad.Get(), D3D_FEATURE_LEVEL_12_0, IID_PPV_ARGS(&dev)));
	D3D12_COMMAND_QUEUE_DESC qd{};
	CHECK(dev->CreateCommandQueue(&qd, IID_PPV_ARGS(&queue)));
	for (auto& a : alloc)
		CHECK(dev->CreateCommandAllocator(D3D12_COMMAND_LIST_TYPE_DIRECT, IID_PPV_ARGS(&a)));
	CHECK(dev->CreateCommandList(0, D3D12_COMMAND_LIST_TYPE_DIRECT, alloc[0].Get(), nullptr, IID_PPV_ARGS(&cl)));
	cl->Close();
	D3D12_DESCRIPTOR_HEAP_DESC hd{ D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV, 128, D3D12_DESCRIPTOR_HEAP_FLAG_SHADER_VISIBLE };
	CHECK(dev->CreateDescriptorHeap(&hd, IID_PPV_ARGS(&srvHeap)));
	D3D12_DESCRIPTOR_HEAP_DESC rd{ D3D12_DESCRIPTOR_HEAP_TYPE_RTV, 2 };
	CHECK(dev->CreateDescriptorHeap(&rd, IID_PPV_ARGS(&rtvHeap)));
	srvInc = dev->GetDescriptorHandleIncrementSize(D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV);
	rtvInc = dev->GetDescriptorHandleIncrementSize(D3D12_DESCRIPTOR_HEAP_TYPE_RTV);
	fenceEvent = CreateEventW(nullptr, FALSE, FALSE, nullptr);
}

// ---------------------------------------------------------------- DLSS (NGX)
static NVSDK_NGX_Parameter *ngxCaps, *ngxParams;
static NVSDK_NGX_Handle* dlss;
static bool dlssAvail, dlssFresh;

static void ngx_init()
{
	NVSDK_NGX_Result r = NVSDK_NGX_D3D12_Init_with_ProjectID("3b6e2d41-8c7a-4f19-a5d2-d2c1e0f7b9a6", NVSDK_NGX_ENGINE_TYPE_CUSTOM, "1.0", L".", dev.Get());
	if (NVSDK_NGX_FAILED(r)) {
		logf("NGX init failed (%08x)\n", (unsigned)r);
		return;
	}
	int avail = 0, needDriver = 0;
	if (NVSDK_NGX_SUCCEED(NVSDK_NGX_D3D12_GetCapabilityParameters(&ngxCaps))) {
		NVSDK_NGX_Parameter_GetI(ngxCaps, NVSDK_NGX_Parameter_SuperSampling_Available, &avail);
		NVSDK_NGX_Parameter_GetI(ngxCaps, NVSDK_NGX_Parameter_SuperSampling_NeedsUpdatedDriver, &needDriver);
	}
	NVSDK_NGX_D3D12_AllocateParameters(&ngxParams);
	dlssAvail = avail && ngxParams;
	logf("DLSS Super Resolution: %s%s\n", dlssAvail ? "available" : "NOT available (nvngx_dlss.dll next to d2rt.exe?)", needDriver ? ", driver update needed" : "");
}

static void dlss_release()
{
	if (dlss) {
		gpu_flush();
		NVSDK_NGX_D3D12_ReleaseFeature(dlss);
		dlss = nullptr;
	}
}

// Created on this command list; evaluated from the next frame on.
static bool dlss_ready()
{
	if (dlss)
		return true;
	static int fails;
	if (!dlssAvail || fails >= 3)
		return false;
	Busy busy;
	NVSDK_NGX_DLSS_Create_Params cp{};
	cp.Feature = { W, H, W, H, NVSDK_NGX_PerfQuality_Value_DLAA };
	cp.InFeatureCreateFlags = NVSDK_NGX_DLSS_Feature_Flags_MVLowRes;
	NVSDK_NGX_Result r = NGX_D3D12_CREATE_DLSS_EXT(cl.Get(), 1, 1, &dlss, ngxParams, &cp);
	logf("DLSS (DLAA %ux%u): %s (%08x)\n", W, H, NVSDK_NGX_SUCCEED(r) ? "created" : "create FAILED", (unsigned)r);
	if (NVSDK_NGX_FAILED(r)) {
		dlss = nullptr;
		fails++;
	}
	dlssFresh = true;
	return false;
}

// ---------------------------------------------------------------- DLSS 5 neural rendering (unofficial)
// No public SDK. Driven the way the community integrations do it: the model (nvngx_dlssnr.dll, supplied by the player)
// is NGX feature 18 with "DLSSNR.*" parameters on the capability block, called through d2rt_nvngx.dll_forwarder.dll
// because the model only accepts callers named like nvngx.dll. Runs on the anti-aliased world; its picture is blended
// back by luminance/colour strength with a highlight guard (RenoDX's composition idea).
typedef int (*PFN_FwdLoad)(const wchar_t*);
typedef int (*PFN_FwdInit)(unsigned long long, const wchar_t*, void*, int, const void*);
typedef int (*PFN_FwdCreate)(void*, int, void*, void**);
typedef int (*PFN_FwdEval)(void*, void*, void*);
typedef int (*PFN_FwdRelease)(void*);
static struct {
	bool tried, ok;
	PFN_FwdCreate create;
	PFN_FwdEval eval;
	PFN_FwdRelease release;
	void* feature;
	float built[6]; // style, preset, intensity, structure, tone, resolution the model was created with
	UINT w, h;      // its working size
	bool fresh;
} nr;
static ComPtr<ID3D12Resource> nrIn, nrOut, nrSmall;
static ComPtr<ID3D12RootSignature> nrRoot;
static ComPtr<ID3D12PipelineState> nrBlendPso, nrBlitPso;
enum { RTV_NRSMALL, RTV_OUT };

static const char* kNrShaders = R"(
Texture2D<float4> orig : register(t0);
Texture2D<float4> model : register(t1);
SamplerState lin : register(s0);
cbuffer K : register(b0) { float strength, colour, guard, pad; float2 modelScale, invSize; };
float lum(float3 c) { return dot(c, float3(0.2126, 0.7152, 0.0722)); }
float4 VSFull(uint id : SV_VertexID) : SV_Position { float2 uv = float2((id << 1) & 2, id & 2); return float4(uv * float2(2, -2) + float2(-1, 1), 0, 1); }
float4 PSBlend(float4 pos : SV_Position) : SV_Target {
	float3 o = pow(saturate(orig.Load(int3(pos.xy, 0)).rgb), 2.2);
	float2 uv = min(pos.xy * invSize * modelScale, modelScale - 0.5 * invSize);
	float3 m = pow(saturate(model.SampleLevel(lin, uv, 0).rgb), 2.2);
	float r = min(lum(m) / max(lum(o), 1e-4), guard);
	float3 capped = m * min(1, guard * max(lum(o), 1e-4) / max(lum(m), 1e-4));
	return float4(pow(saturate(lerp(o, lerp(o * r, capped, colour), strength)), 1 / 2.2), 1);
}
float4 PSBlit(float4 pos : SV_Position) : SV_Target { return orig.SampleLevel(lin, pos.xy * invSize, 0); }
)";

static ComPtr<ID3DBlob> compile(const char* src, const char* entry, const char* target)
{
	ComPtr<ID3DBlob> b, err;
	if (FAILED(D3DCompile(src, strlen(src), nullptr, nullptr, nullptr, entry, target, D3DCOMPILE_OPTIMIZATION_LEVEL3, 0, &b, &err)))
		fail(err ? (const char*)err->GetBufferPointer() : entry, E_FAIL);
	return b;
}

static void nr_pipelines()
{
	D3D12_DESCRIPTOR_RANGE range{ D3D12_DESCRIPTOR_RANGE_TYPE_SRV, 2, 0, 0, 0 };
	D3D12_ROOT_PARAMETER rp[2]{};
	rp[0].ParameterType = D3D12_ROOT_PARAMETER_TYPE_DESCRIPTOR_TABLE, rp[0].DescriptorTable = { 1, &range };
	rp[1].ParameterType = D3D12_ROOT_PARAMETER_TYPE_32BIT_CONSTANTS, rp[1].Constants = { 0, 0, 8 };
	D3D12_STATIC_SAMPLER_DESC lin{ D3D12_FILTER_MIN_MAG_MIP_LINEAR, D3D12_TEXTURE_ADDRESS_MODE_CLAMP, D3D12_TEXTURE_ADDRESS_MODE_CLAMP, D3D12_TEXTURE_ADDRESS_MODE_CLAMP,
		0, 1, D3D12_COMPARISON_FUNC_NEVER, D3D12_STATIC_BORDER_COLOR_OPAQUE_WHITE, 0, 0, 0, 0, D3D12_SHADER_VISIBILITY_PIXEL };
	D3D12_ROOT_SIGNATURE_DESC rs{ 2, rp, 1, &lin, D3D12_ROOT_SIGNATURE_FLAG_NONE };
	ComPtr<ID3DBlob> blob, err;
	CHECK(D3D12SerializeRootSignature(&rs, D3D_ROOT_SIGNATURE_VERSION_1, &blob, &err));
	CHECK(dev->CreateRootSignature(0, blob->GetBufferPointer(), blob->GetBufferSize(), IID_PPV_ARGS(&nrRoot)));
	auto vs = compile(kNrShaders, "VSFull", "vs_5_1"), ps = compile(kNrShaders, "PSBlend", "ps_5_1"), bps = compile(kNrShaders, "PSBlit", "ps_5_1");
	D3D12_GRAPHICS_PIPELINE_STATE_DESC pd{};
	pd.pRootSignature = nrRoot.Get();
	pd.VS = { vs->GetBufferPointer(), vs->GetBufferSize() };
	pd.PS = { ps->GetBufferPointer(), ps->GetBufferSize() };
	pd.PrimitiveTopologyType = D3D12_PRIMITIVE_TOPOLOGY_TYPE_TRIANGLE;
	pd.RasterizerState.FillMode = D3D12_FILL_MODE_SOLID, pd.RasterizerState.CullMode = D3D12_CULL_MODE_NONE;
	pd.BlendState.RenderTarget[0].RenderTargetWriteMask = D3D12_COLOR_WRITE_ENABLE_ALL;
	pd.SampleMask = UINT_MAX, pd.NumRenderTargets = 1, pd.RTVFormats[0] = DXGI_FORMAT_R8G8B8A8_UNORM, pd.SampleDesc.Count = 1;
	CHECK(dev->CreateGraphicsPipelineState(&pd, IID_PPV_ARGS(&nrBlendPso)));
	pd.PS = { bps->GetBufferPointer(), bps->GetBufferSize() };
	CHECK(dev->CreateGraphicsPipelineState(&pd, IID_PPV_ARGS(&nrBlitPso)));
}

static bool nr_load()
{
	if (nr.tried)
		return nr.ok;
	static ULONGLONG next_look;
	if (GetTickCount64() < next_look)
		return false;
	next_look = GetTickCount64() + 2000; // the player may copy the DLL in while the game runs
	wchar_t model[MAX_PATH];
	if (!ngxCaps || !GetFullPathNameW(L"nvngx_dlssnr.dll", MAX_PATH, model, nullptr) || GetFileAttributesW(model) == INVALID_FILE_ATTRIBUTES) {
		static bool said;
		if (!said)
			note(ngxCaps ? "DLSS 5 off: put nvngx_dlssnr.dll in the game folder" : "DLSS 5 off: NGX is unavailable"), said = true;
		return false;
	}
	nr.tried = true;
	Busy busy;
	HMODULE fwd = LoadLibraryW(L"d2rt_nvngx.dll_forwarder.dll");
	PFN_FwdLoad load = fwd ? (PFN_FwdLoad)GetProcAddress(fwd, "fwd_load") : nullptr;
	PFN_FwdInit init = fwd ? (PFN_FwdInit)GetProcAddress(fwd, "fwd_init") : nullptr;
	nr.create = fwd ? (PFN_FwdCreate)GetProcAddress(fwd, "fwd_create") : nullptr;
	nr.eval = fwd ? (PFN_FwdEval)GetProcAddress(fwd, "fwd_evaluate") : nullptr;
	nr.release = fwd ? (PFN_FwdRelease)GetProcAddress(fwd, "fwd_release") : nullptr;
	if (!load || !init || !nr.create || !nr.eval || !nr.release) {
		note("DLSS 5 off: d2rt_nvngx.dll_forwarder.dll missing or incomplete");
		return false;
	}
	if (!load(model)) {
		note("DLSS 5 off: nvngx_dlssnr.dll would not load (%lu)", GetLastError());
		return false;
	}
	int r = init(0x24480451ull, L".", dev.Get(), 0x15, ngxCaps); // what the working community integration passes
	note(r == 1 ? "DLSS 5 loaded" : "DLSS 5 off: the model would not start (%08x)", (unsigned)r);
	nr.ok = r == 1;
	if (nr.ok)
		nr_pipelines();
	return nr.ok;
}

static void nr_params(const D2RTFrame& f, bool atCreate)
{
	NVSDK_NGX_Parameter* P = ngxCaps;
	NVSDK_NGX_Parameter_SetI(P, "DLSSNR.Enabled", 1);
	NVSDK_NGX_Parameter_SetI(P, "DLSSNR.Width", (int)nr.w);
	NVSDK_NGX_Parameter_SetI(P, "DLSSNR.Height", (int)nr.h);
	if (atCreate) {
		NVSDK_NGX_Parameter_SetI(P, "CreationNodeMask", 1);
		NVSDK_NGX_Parameter_SetI(P, "VisibilityNodeMask", 1);
		NVSDK_NGX_Parameter_SetI(P, "DLSSNR.Hint.Render.Preset", (int)f.nr[4]);
		NVSDK_NGX_Parameter_SetI(P, "DLSSNR.UICorrection", 1);
	}
	NVSDK_NGX_Parameter_SetF(P, "DLSSNR.Intensity", f.nr[5]);
	NVSDK_NGX_Parameter_SetI(P, "DLSSNR.Style", (int)f.nr[3]);
	NVSDK_NGX_Parameter_SetF(P, "DLSSNR.LocalStructureStrength", f.nr[6]);
	NVSDK_NGX_Parameter_SetF(P, "DLSSNR.LocalToneStrength", f.nr[7]);
	NVSDK_NGX_Parameter_SetF(P, "DLSSNR.SkinStructureStrength", -1.0f);
	NVSDK_NGX_Parameter_SetI(P, "DLSSNR.UseAutoMask", 1);
	for (const char* k : { "DLSSNR.UI", "DLSSNR.UIAlpha", "DLSSNR.Backbuffer" })
		NVSDK_NGX_Parameter_SetVoidPointer(P, k, nullptr);
}

static void nr_release()
{
	if (nr.feature) {
		gpu_flush();
		nr.release(nr.feature);
		nr.feature = nullptr;
	}
}

// Created on this command list; evaluated from the next frame on (creating and evaluating together hung GPUs).
static bool nr_ready(const D2RTFrame& f)
{
	const float want[6] = { f.nr[3], f.nr[4], f.nr[5], f.nr[6], f.nr[7], f.nr[8] };
	if (nr.feature && !memcmp(want, nr.built, sizeof want) && nrIn)
		return true;
	nr_release();
	static int fails;
	if (fails >= 3)
		return false;
	Busy busy;
	nr.w = std::max(64u, (UINT)(W * want[5] / 100) & ~7u);
	nr.h = std::max(64u, (UINT)(H * want[5] / 100) & ~7u);
	nr_params(f, true);
	int r = nr.create(cl.Get(), 18, ngxCaps, &nr.feature);
	if (r != 1 || !nr.feature) {
		nr.feature = nullptr;
		fails++;
		note("DLSS 5: create failed (%08x)%s", (unsigned)r, fails >= 3 ? ", giving up for this session" : "");
	} else {
		memcpy(nr.built, want, sizeof want);
		nr.fresh = true;
		note("DLSS 5 running (model at %ux%u)", nr.w, nr.h);
	}
	return false;
}

// out (RENDER_TARGET on entry and exit) -> model -> blended back into out.
static void nr_pass(const D2RTFrame& f, bool reset, UINT tbl)
{
	const auto SR = D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE | D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE;
	const auto UA = D3D12_RESOURCE_STATE_UNORDERED_ACCESS;
	ID3D12Resource* out = img[D2RT_OUT].Get();
	transition(out, D3D12_RESOURCE_STATE_RENDER_TARGET, D3D12_RESOURCE_STATE_COPY_SOURCE);
	cl->CopyResource(nrIn.Get(), out);
	transition(nrIn.Get(), D3D12_RESOURCE_STATE_COPY_DEST, SR);
	ID3D12DescriptorHeap* heaps[] = { srvHeap.Get() };
	auto fullscreen = [&](ID3D12PipelineState* pso, D3D12_CPU_DESCRIPTOR_HANDLE target, UINT w, UINT h, UINT t, const float* k) {
		cl->OMSetRenderTargets(1, &target, FALSE, nullptr);
		D3D12_VIEWPORT v{ 0, 0, (float)w, (float)h, 0, 1 };
		D3D12_RECT r{ 0, 0, (LONG)w, (LONG)h };
		cl->RSSetViewports(1, &v);
		cl->RSSetScissorRects(1, &r);
		cl->SetDescriptorHeaps(1, heaps);
		cl->SetGraphicsRootSignature(nrRoot.Get());
		cl->SetPipelineState(pso);
		cl->SetGraphicsRootDescriptorTable(0, gpu_desc(t));
		cl->SetGraphicsRoot32BitConstants(1, 8, k, 0);
		cl->IASetPrimitiveTopology(D3D_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
		cl->DrawInstanced(3, 1, 0, 0);
	};
	make_srv(nrIn.Get(), tbl, DXGI_FORMAT_R8G8B8A8_UNORM);
	make_srv(nrIn.Get(), tbl + 1, DXGI_FORMAT_R8G8B8A8_UNORM);
	transition(nrSmall.Get(), SR, D3D12_RESOURCE_STATE_RENDER_TARGET);
	const float kb[8] = { 0, 0, 0, 0, 1, 1, 1.0f / nr.w, 1.0f / nr.h };
	fullscreen(nrBlitPso.Get(), rtv(RTV_NRSMALL), nr.w, nr.h, tbl, kb);
	transition(nrSmall.Get(), D3D12_RESOURCE_STATE_RENDER_TARGET, SR);

	ID3D12Resource *depth = img[D2RT_DEPTH].Get(), *motion = img[D2RT_MOTION].Get();
	transition(depth, D3D12_RESOURCE_STATE_COMMON, SR);
	transition(motion, D3D12_RESOURCE_STATE_COMMON, SR);
	NVSDK_NGX_Parameter* P = ngxCaps;
	nr_params(f, false);
	NVSDK_NGX_Parameter_SetVoidPointer(P, "DLSSNR.Color", nrSmall.Get());
	NVSDK_NGX_Parameter_SetVoidPointer(P, "DLSSNR.Depth", depth);
	NVSDK_NGX_Parameter_SetVoidPointer(P, "DLSSNR.MVec", motion);
	NVSDK_NGX_Parameter_SetVoidPointer(P, "DLSSNR.Output", nrOut.Get());
	NVSDK_NGX_Parameter_SetI(P, "DLSSNR.DepthInverted", 0);
	NVSDK_NGX_Parameter_SetI(P, "DLSSNR.Reset", (reset || nr.fresh) ? 1 : 0);
	struct { const char* k; UINT w, h; } sub[] = { { "Color", nr.w, nr.h }, { "Output", nr.w, nr.h }, { "Depth", W, H }, { "MVec", W, H } };
	char name[64];
	for (auto& s : sub) {
		snprintf(name, sizeof name, "DLSSNR.%sSubrectBaseX", s.k), NVSDK_NGX_Parameter_SetI(P, name, 0);
		snprintf(name, sizeof name, "DLSSNR.%sSubrectBaseY", s.k), NVSDK_NGX_Parameter_SetI(P, name, 0);
		snprintf(name, sizeof name, "DLSSNR.%sSubrectWidth", s.k), NVSDK_NGX_Parameter_SetI(P, name, (int)s.w);
		snprintf(name, sizeof name, "DLSSNR.%sSubrectHeight", s.k), NVSDK_NGX_Parameter_SetI(P, name, (int)s.h);
	}
	NVSDK_NGX_Parameter_SetF(P, "DLSSNR.MVecScaleX", 1.0f);
	NVSDK_NGX_Parameter_SetF(P, "DLSSNR.MVecScaleY", 1.0f);
	int r = nr.eval(cl.Get(), nr.feature, P);
	static int evalFails;
	if (r != 1 && evalFails++ < 5)
		logf("DLSS 5: evaluate failed (%08x)\n", (unsigned)r);
	nr.fresh = false;
	transition(depth, SR, D3D12_RESOURCE_STATE_COMMON);
	transition(motion, SR, D3D12_RESOURCE_STATE_COMMON);
	uav_barrier(nrOut.Get());
	transition(nrOut.Get(), UA, SR);

	transition(out, D3D12_RESOURCE_STATE_COPY_SOURCE, D3D12_RESOURCE_STATE_RENDER_TARGET);
	make_srv(nrIn.Get(), tbl + 2, DXGI_FORMAT_R8G8B8A8_UNORM);
	make_srv(nrOut.Get(), tbl + 3, DXGI_FORMAT_R8G8B8A8_UNORM);
	const float kc[8] = { r == 1 ? f.nr[0] : 0.0f, f.nr[1], f.nr[2], 0, (float)nr.w / W, (float)nr.h / H, 1.0f / W, 1.0f / H };
	fullscreen(nrBlendPso.Get(), rtv(RTV_OUT), W, H, tbl + 2, kc);
	transition(nrOut.Get(), SR, UA);
	transition(nrIn.Get(), SR, D3D12_RESOURCE_STATE_COPY_DEST);
}

// ---------------------------------------------------------------- ray tracing (DXR 1.1 inline ray queries)
// The scene is a triangle grid made from the game's height buffer each frame (rt.hlsl: grid), one bottom-level
// structure rebuilt for speed, one instance. History textures ping-pong between frames.
static ComPtr<ID3D12Device5> dev5;
static ComPtr<ID3D12GraphicsCommandList4> cl4;
static bool rtAvail, rtFresh;
static ComPtr<ID3D12RootSignature> rtRoot;
static ComPtr<ID3D12PipelineState> rtGrid, rtTrace, rtResolve;
static ComPtr<ID3D12Resource> rtHist[2][6], rtVerts, rtBlas, rtTlas, rtScratch, rtInst, rtConsts[FRAMES];
static UINT rtPing, rtDetail, rtCells[2];
enum { RT_TABLE = 64, RT_TABLE_SIZE = 21 }; // two descriptor tables (ping, pong), after the DLSS 5 ones
struct RTConsts { float fx[2]; uint32_t cells[2]; uint32_t frame, reset, pad0, pad1; D2RTTrace rt; }; // = rt.hlsl Consts

static void rt_init()
{
	D3D12_FEATURE_DATA_D3D12_OPTIONS5 o5{};
	if (FAILED(dev.As(&dev5)) || FAILED(cl.As(&cl4)) || FAILED(dev->CheckFeatureSupport(D3D12_FEATURE_D3D12_OPTIONS5, &o5, sizeof o5)) || o5.RaytracingTier < D3D12_RAYTRACING_TIER_1_1) {
		logf("ray tracing: no DXR 1.1 on this GPU / driver\n");
		return;
	}
	D3D12_DESCRIPTOR_RANGE ranges[2] = { { D3D12_DESCRIPTOR_RANGE_TYPE_SRV, 10, 1, 0, 0 }, { D3D12_DESCRIPTOR_RANGE_TYPE_UAV, 11, 1, 0, 10 } };
	D3D12_ROOT_PARAMETER rp[5]{};
	rp[0].ParameterType = D3D12_ROOT_PARAMETER_TYPE_SRV, rp[0].Descriptor = { 0, 0 };  // t0 scene
	rp[1].ParameterType = D3D12_ROOT_PARAMETER_TYPE_SRV, rp[1].Descriptor = { 11, 0 }; // t11 grid vertices
	rp[2].ParameterType = D3D12_ROOT_PARAMETER_TYPE_SRV, rp[2].Descriptor = { 12, 0 }; // t12 constants
	rp[3].ParameterType = D3D12_ROOT_PARAMETER_TYPE_UAV, rp[3].Descriptor = { 0, 0 };  // u0 grid vertices
	rp[4].ParameterType = D3D12_ROOT_PARAMETER_TYPE_DESCRIPTOR_TABLE, rp[4].DescriptorTable = { 2, ranges };
	D3D12_STATIC_SAMPLER_DESC lin{ D3D12_FILTER_MIN_MAG_MIP_LINEAR, D3D12_TEXTURE_ADDRESS_MODE_CLAMP, D3D12_TEXTURE_ADDRESS_MODE_CLAMP, D3D12_TEXTURE_ADDRESS_MODE_CLAMP,
		0, 1, D3D12_COMPARISON_FUNC_NEVER, D3D12_STATIC_BORDER_COLOR_OPAQUE_WHITE, 0, 0, 0, 0, D3D12_SHADER_VISIBILITY_ALL };
	D3D12_ROOT_SIGNATURE_DESC rs{ 5, rp, 1, &lin, D3D12_ROOT_SIGNATURE_FLAG_NONE };
	ComPtr<ID3DBlob> blob, err;
	CHECK(D3D12SerializeRootSignature(&rs, D3D_ROOT_SIGNATURE_VERSION_1, &blob, &err));
	CHECK(dev->CreateRootSignature(0, blob->GetBufferPointer(), blob->GetBufferSize(), IID_PPV_ARGS(&rtRoot)));
	auto pso = [](const unsigned char* code, size_t size, ComPtr<ID3D12PipelineState>& out) {
		D3D12_COMPUTE_PIPELINE_STATE_DESC d{};
		d.pRootSignature = rtRoot.Get(), d.CS = { code, size };
		return SUCCEEDED(dev->CreateComputePipelineState(&d, IID_PPV_ARGS(&out)));
	};
	if (!pso(g_rt_grid, sizeof g_rt_grid, rtGrid) || !pso(g_rt_trace, sizeof g_rt_trace, rtTrace) || !pso(g_rt_resolve, sizeof g_rt_resolve, rtResolve)) {
		logf("ray tracing: shaders rejected by the driver\n");
		return;
	}
	for (auto& c : rtConsts)
		c = buffer(sizeof(RTConsts), D3D12_HEAP_TYPE_UPLOAD, D3D12_RESOURCE_STATE_GENERIC_READ);
	rtAvail = true;
	logf("ray tracing: available\n");
}

static D3D12_RAYTRACING_GEOMETRY_DESC rt_geometry()
{
	D3D12_RAYTRACING_GEOMETRY_DESC g{};
	g.Type = D3D12_RAYTRACING_GEOMETRY_TYPE_TRIANGLES, g.Flags = D3D12_RAYTRACING_GEOMETRY_FLAG_OPAQUE;
	g.Triangles.VertexFormat = DXGI_FORMAT_R32G32B32_FLOAT;
	g.Triangles.VertexCount = rtCells[0] * rtCells[1] * 6;
	g.Triangles.VertexBuffer = { rtVerts ? rtVerts->GetGPUVirtualAddress() : 0, 12 };
	return g;
}
static D3D12_BUILD_RAYTRACING_ACCELERATION_STRUCTURE_INPUTS rt_inputs(bool top, const D3D12_RAYTRACING_GEOMETRY_DESC* g)
{
	D3D12_BUILD_RAYTRACING_ACCELERATION_STRUCTURE_INPUTS in{};
	in.Type = top ? D3D12_RAYTRACING_ACCELERATION_STRUCTURE_TYPE_TOP_LEVEL : D3D12_RAYTRACING_ACCELERATION_STRUCTURE_TYPE_BOTTOM_LEVEL;
	in.Flags = D3D12_RAYTRACING_ACCELERATION_STRUCTURE_BUILD_FLAG_PREFER_FAST_BUILD;
	in.NumDescs = 1, in.DescsLayout = D3D12_ELEMENTS_LAYOUT_ARRAY;
	if (top)
		in.InstanceDescs = rtInst ? rtInst->GetGPUVirtualAddress() : 0;
	else
		in.pGeometryDescs = g;
	return in;
}

// Grid vertices and acceleration structures for cells of c effects px.
static void rt_alloc(UINT c)
{
	Busy busy;
	const ULONGLONG t0 = GetTickCount64();
	gpu_flush();
	rtDetail = c, rtCells[0] = (FW + c - 1) / c, rtCells[1] = (FH + c - 1) / c;
	rtVerts = buffer((UINT64)rtCells[0] * rtCells[1] * 72, D3D12_HEAP_TYPE_DEFAULT, D3D12_RESOURCE_STATE_UNORDERED_ACCESS, D3D12_RESOURCE_FLAG_ALLOW_UNORDERED_ACCESS);
	rtInst = buffer(sizeof(D3D12_RAYTRACING_INSTANCE_DESC), D3D12_HEAP_TYPE_UPLOAD, D3D12_RESOURCE_STATE_GENERIC_READ);
	const auto g = rt_geometry();
	const auto bin = rt_inputs(false, &g), tin = rt_inputs(true, nullptr);
	D3D12_RAYTRACING_ACCELERATION_STRUCTURE_PREBUILD_INFO bi{}, ti{};
	dev5->GetRaytracingAccelerationStructurePrebuildInfo(&bin, &bi);
	dev5->GetRaytracingAccelerationStructurePrebuildInfo(&tin, &ti);
	const auto AS = D3D12_RESOURCE_STATE_RAYTRACING_ACCELERATION_STRUCTURE;
	rtBlas = buffer(bi.ResultDataMaxSizeInBytes, D3D12_HEAP_TYPE_DEFAULT, AS, D3D12_RESOURCE_FLAG_ALLOW_UNORDERED_ACCESS);
	rtTlas = buffer(ti.ResultDataMaxSizeInBytes, D3D12_HEAP_TYPE_DEFAULT, AS, D3D12_RESOURCE_FLAG_ALLOW_UNORDERED_ACCESS);
	rtScratch = buffer(std::max(bi.ScratchDataSizeInBytes, ti.ScratchDataSizeInBytes), D3D12_HEAP_TYPE_DEFAULT, D3D12_RESOURCE_STATE_UNORDERED_ACCESS, D3D12_RESOURCE_FLAG_ALLOW_UNORDERED_ACCESS);
	D3D12_RAYTRACING_INSTANCE_DESC inst{};
	inst.Transform[0][0] = inst.Transform[1][1] = inst.Transform[2][2] = 1.0f;
	inst.InstanceMask = 0xFF, inst.AccelerationStructure = rtBlas->GetGPUVirtualAddress();
	void* p;
	CHECK(rtInst->Map(0, nullptr, &p));
	memcpy(p, &inst, sizeof inst);
	rtInst->Unmap(0, nullptr);
	logf("ray tracing: grid %ux%u (%.0f MB, %llu ms)\n", rtCells[0], rtCells[1], (rtCells[0] * rtCells[1] * 72.0 + bi.ResultDataMaxSizeInBytes + rtScratch->GetDesc().Width) / 1048576.0, GetTickCount64() - t0);
}

// History textures and the descriptor tables, for new images.
static void rt_images()
{
	rtDetail = 0, rtFresh = true;
	if (!rtAvail)
		return;
	for (auto& set : rtHist)
		for (auto& t : set)
			t = texture2d(FW, FH, DXGI_FORMAT_R16G16B16A16_FLOAT, D3D12_RESOURCE_STATE_UNORDERED_ACCESS, D3D12_RESOURCE_FLAG_ALLOW_UNORDERED_ACCESS);
	for (UINT p = 0; p < 2; p++) {
		const UINT t = RT_TABLE + p * RT_TABLE_SIZE;
		for (UINT i = 0; i < 4; i++) // t1..t4: height, albedo, scene, emission
			make_srv(img[D2RT_HEIGHT + i].Get(), t + i, img[D2RT_HEIGHT + i]->GetDesc().Format);
		for (UINT i = 0; i < 6; i++) {
			make_srv(rtHist[p ^ 1][i].Get(), t + 4 + i, DXGI_FORMAT_R16G16B16A16_FLOAT); // t5..t10: last frame
			make_uav(rtHist[p][i].Get(), t + 10 + i);                                     // u1..u6: this frame
		}
		for (UINT i = 0; i < 5; i++) // u7..u11: what the game reads
			make_uav(img[D2RT_SHADOW0 + i].Get(), t + 16 + i);
	}
}

static void copy_inputs(int from, int to) // the game's pictures: shared buffers -> textures
{
	for (int i = from; i < to; i++) {
		const auto d = img[i]->GetDesc();
		D3D12_TEXTURE_COPY_LOCATION dst{ img[i].Get(), D3D12_TEXTURE_COPY_TYPE_SUBRESOURCE_INDEX }, from{ src[i].Get(), D3D12_TEXTURE_COPY_TYPE_PLACED_FOOTPRINT };
		from.PlacedFootprint.Footprint = { d.Format, (UINT)d.Width, d.Height, 1, D2RT_PITCH(d.Width, D2RT_BPP[i]) };
		transition(img[i].Get(), D3D12_RESOURCE_STATE_COMMON, D3D12_RESOURCE_STATE_COPY_DEST);
		cl->CopyTextureRegion(&dst, 0, 0, 0, &from, nullptr);
		transition(img[i].Get(), D3D12_RESOURCE_STATE_COPY_DEST, D3D12_RESOURCE_STATE_COMMON);
	}
}

static void frame_trace(const D2RTFrame& f, UINT a)
{
	copy_inputs(D2RT_HEIGHT, D2RT_INPUTS);
	if (!rtAvail)
		return; // the game checks the status bit; nothing to do
	const UINT c = f.rt.detail >= 4.0f ? 4 : f.rt.detail >= 2.0f ? 2 : 1;
	if (c != rtDetail)
		rt_alloc(c);
	const RTConsts k{ { (float)FW, (float)FH }, { rtCells[0], rtCells[1] }, f.frame, (f.reset || rtFresh) ? 1u : 0u, 0, 0, f.rt };
	void* p;
	CHECK(rtConsts[a]->Map(0, nullptr, &p));
	memcpy(p, &k, sizeof k);
	rtConsts[a]->Unmap(0, nullptr);

	const auto SR = D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE, UA = D3D12_RESOURCE_STATE_UNORDERED_ACCESS, CO = D3D12_RESOURCE_STATE_COMMON;
	const UINT ping = rtPing, pong = ping ^ 1; // write ping, read pong (last frame)
	for (int i = D2RT_HEIGHT; i < D2RT_INPUTS; i++)
		transition(img[i].Get(), CO, SR);
	for (auto& t : rtHist[pong])
		transition(t.Get(), UA, SR);
	ID3D12DescriptorHeap* heaps[] = { srvHeap.Get() };
	cl->SetDescriptorHeaps(1, heaps);
	cl->SetComputeRootSignature(rtRoot.Get());
	cl->SetComputeRootShaderResourceView(0, rtTlas->GetGPUVirtualAddress());
	cl->SetComputeRootShaderResourceView(1, rtVerts->GetGPUVirtualAddress());
	cl->SetComputeRootShaderResourceView(2, rtConsts[a]->GetGPUVirtualAddress());
	cl->SetComputeRootUnorderedAccessView(3, rtVerts->GetGPUVirtualAddress());
	cl->SetComputeRootDescriptorTable(4, gpu_desc(RT_TABLE + ping * RT_TABLE_SIZE));
	cl->SetPipelineState(rtGrid.Get());
	cl->Dispatch((rtCells[0] + 7) / 8, (rtCells[1] + 7) / 8, 1);
	transition(rtVerts.Get(), UA, SR);

	const auto g = rt_geometry();
	D3D12_BUILD_RAYTRACING_ACCELERATION_STRUCTURE_DESC b{};
	b.DestAccelerationStructureData = rtBlas->GetGPUVirtualAddress(), b.ScratchAccelerationStructureData = rtScratch->GetGPUVirtualAddress();
	b.Inputs = rt_inputs(false, &g);
	cl4->BuildRaytracingAccelerationStructure(&b, 0, nullptr);
	uav_barrier(nullptr); // the bottom level is done, the scratch free again
	b.DestAccelerationStructureData = rtTlas->GetGPUVirtualAddress();
	b.Inputs = rt_inputs(true, nullptr);
	cl4->BuildRaytracingAccelerationStructure(&b, 0, nullptr);
	uav_barrier(nullptr);

	cl->SetPipelineState(rtTrace.Get());
	cl->Dispatch((FW + 7) / 8, (FH + 7) / 8, 1);
	uav_barrier(nullptr);
	for (int i = D2RT_SHADOW0; i < D2RT_IMAGES; i++)
		transition(img[i].Get(), CO, UA);
	cl->SetPipelineState(rtResolve.Get());
	cl->Dispatch((FW + 7) / 8, (FH + 7) / 8, 1);
	uav_barrier(nullptr);
	for (int i = D2RT_SHADOW0; i < D2RT_IMAGES; i++)
		transition(img[i].Get(), UA, CO);
	transition(rtVerts.Get(), SR, UA);
	for (auto& t : rtHist[pong])
		transition(t.Get(), SR, UA);
	for (int i = D2RT_HEIGHT; i < D2RT_INPUTS; i++)
		transition(img[i].Get(), SR, CO);
	rtPing = pong, rtFresh = false;
}

// ---------------------------------------------------------------- shared images
static HANDLE gameProc;
static uint64_t give(ID3D12DeviceChild* obj) // a shared NT handle to obj, in the game process
{
	HANDLE h, theirs = nullptr;
	CHECK(dev->CreateSharedHandle(obj, nullptr, GENERIC_ALL, nullptr, &h));
	if (!DuplicateHandle(GetCurrentProcess(), h, gameProc, &theirs, 0, FALSE, DUPLICATE_SAME_ACCESS | DUPLICATE_CLOSE_SOURCE))
		logf("DuplicateHandle failed (%lu)\n", GetLastError());
	return (uint64_t)(uintptr_t)theirs;
}

static void make_images()
{
	dlss_release();
	nr_release();
	gpu_flush();
	for (auto& i : img)
		i.Reset();
	fence.Reset();
	gen = sh->req_gen, W = sh->req_w, H = sh->req_h, FW = std::max((UINT)sh->req_fx_w, 8u), FH = std::max((UINT)sh->req_fx_h, 8u);
	const auto RGBA8 = DXGI_FORMAT_R8G8B8A8_UNORM, RG16F = DXGI_FORMAT_R16G16_FLOAT, RGBA16F = DXGI_FORMAT_R16G16B16A16_FLOAT;
	const DXGI_FORMAT fmt[D2RT_IMAGES] = { RGBA8, DXGI_FORMAT_R32_FLOAT, RG16F, RG16F, RGBA8, RGBA8, RGBA16F, RGBA8, RGBA8, RGBA8, RGBA8, RGBA16F, RGBA16F };
	for (auto& s : src)
		s.Reset();
	for (int i = 0; i < D2RT_IMAGES; i++) {
		const bool out = i >= D2RT_INPUTS;
		const UINT w = D2RT_IS_FX[i] ? FW : W, h = D2RT_IS_FX[i] ? FH : H;
		img[i] = texture2d(w, h, fmt[i], D3D12_RESOURCE_STATE_COMMON,
			out ? D3D12_RESOURCE_FLAG_ALLOW_SIMULTANEOUS_ACCESS | D3D12_RESOURCE_FLAG_ALLOW_UNORDERED_ACCESS | (i == D2RT_OUT ? D3D12_RESOURCE_FLAG_ALLOW_RENDER_TARGET : D3D12_RESOURCE_FLAG_NONE) : D3D12_RESOURCE_FLAG_NONE, out);
		ID3D12Resource* shared = img[i].Get();
		if (!out) {
			D3D12_HEAP_PROPERTIES hp{ D3D12_HEAP_TYPE_DEFAULT };
			D3D12_RESOURCE_DESC bd{};
			bd.Dimension = D3D12_RESOURCE_DIMENSION_BUFFER, bd.Width = (UINT64)D2RT_PITCH(w, D2RT_BPP[i]) * h, bd.Height = 1, bd.DepthOrArraySize = 1, bd.MipLevels = 1;
			bd.SampleDesc.Count = 1, bd.Layout = D3D12_TEXTURE_LAYOUT_ROW_MAJOR;
			CHECK(dev->CreateCommittedResource(&hp, D3D12_HEAP_FLAG_SHARED, &bd, D3D12_RESOURCE_STATE_COMMON, nullptr, IID_PPV_ARGS(&src[i])));
			shared = src[i].Get();
		}
		sh->handle[i] = give(shared);
		const auto rd = shared->GetDesc();
		sh->image_bytes[i] = dev->GetResourceAllocationInfo(0, 1, &rd).SizeInBytes;
	}
	dev->CreateRenderTargetView(img[D2RT_OUT].Get(), nullptr, rtv(RTV_OUT));
	nrIn = texture2d(W, H, DXGI_FORMAT_R8G8B8A8_UNORM, D3D12_RESOURCE_STATE_COPY_DEST, D3D12_RESOURCE_FLAG_NONE);
	nrOut = texture2d(W, H, DXGI_FORMAT_R8G8B8A8_UNORM, D3D12_RESOURCE_STATE_UNORDERED_ACCESS, D3D12_RESOURCE_FLAG_ALLOW_UNORDERED_ACCESS);
	nrSmall = texture2d(W, H, DXGI_FORMAT_R8G8B8A8_UNORM, D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE | D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE, D3D12_RESOURCE_FLAG_ALLOW_RENDER_TARGET);
	dev->CreateRenderTargetView(nrSmall.Get(), nullptr, rtv(RTV_NRSMALL));
	rt_images();
	CHECK(dev->CreateFence(0, D3D12_FENCE_FLAG_SHARED, IID_PPV_ARGS(&fence)));
	sh->handle[D2RT_IMAGES] = give(fence.Get());
	std::fill(std::begin(alloc_done), std::end(alloc_done), 0ull);
	sh->ready_gen = gen;
	logf("images %ux%u, effects %ux%u (generation %u)\n", W, H, FW, FH, gen);
}

// ---------------------------------------------------------------- one request
static void frame_present(const D2RTFrame& f, UINT a) // DLSS on the lit world
{
	ID3D12Resource *color = img[D2RT_COLOR].Get(), *depth = img[D2RT_DEPTH].Get(), *motion = img[D2RT_MOTION].Get(), *out = img[D2RT_OUT].Get();
	copy_inputs(D2RT_COLOR, D2RT_HEIGHT);
	bool done = false;
	if (f.dlss && dlss_ready()) {
		const auto SR = D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE;
		transition(color, D3D12_RESOURCE_STATE_COMMON, SR), transition(depth, D3D12_RESOURCE_STATE_COMMON, SR), transition(motion, D3D12_RESOURCE_STATE_COMMON, SR);
		transition(out, D3D12_RESOURCE_STATE_COMMON, D3D12_RESOURCE_STATE_UNORDERED_ACCESS);
		NVSDK_NGX_D3D12_DLSS_Eval_Params ep{};
		ep.Feature.pInColor = color, ep.Feature.pInOutput = out;
		ep.pInDepth = depth, ep.pInMotionVectors = motion;
		ep.InJitterOffsetX = f.jitter[0], ep.InJitterOffsetY = f.jitter[1]; // NGX takes how far the picture moved, not negated (measured: any other signs blur and flicker)
		ep.InRenderSubrectDimensions = { W, H };
		ep.InReset = f.reset || dlssFresh;
		ep.InMVScaleX = ep.InMVScaleY = 1.0f;
		NVSDK_NGX_Result r = NGX_D3D12_EVALUATE_DLSS_EXT(cl.Get(), dlss, ngxParams, &ep);
		static int fails;
		if (NVSDK_NGX_FAILED(r) && fails++ < 5)
			logf("DLSS evaluate failed (%08x)\n", (unsigned)r);
		dlssFresh = false;
		done = NVSDK_NGX_SUCCEED(r);
		uav_barrier(out);
		transition(color, SR, D3D12_RESOURCE_STATE_COMMON), transition(depth, SR, D3D12_RESOURCE_STATE_COMMON), transition(motion, SR, D3D12_RESOURCE_STATE_COMMON);
		transition(out, D3D12_RESOURCE_STATE_UNORDERED_ACCESS, D3D12_RESOURCE_STATE_RENDER_TARGET);
	}
	if (!done) { // DLSS off or not ready yet: the picture goes through unchanged
		transition(color, D3D12_RESOURCE_STATE_COMMON, D3D12_RESOURCE_STATE_COPY_SOURCE);
		transition(out, D3D12_RESOURCE_STATE_COMMON, D3D12_RESOURCE_STATE_COPY_DEST);
		cl->CopyResource(out, color);
		transition(color, D3D12_RESOURCE_STATE_COPY_SOURCE, D3D12_RESOURCE_STATE_COMMON);
		transition(out, D3D12_RESOURCE_STATE_COPY_DEST, D3D12_RESOURCE_STATE_RENDER_TARGET);
	}
	if (f.dlss5 && nr_load() && nr_ready(f))
		nr_pass(f, f.reset, a * 8);
	transition(out, D3D12_RESOURCE_STATE_RENDER_TARGET, D3D12_RESOURCE_STATE_COMMON);
}

static void frame(uint32_t n)
{
	const D2RTFrame f = sh->slot[n % D2RT_SLOTS];
	const UINT a = n % FRAMES;
	wait_fence(alloc_done[a]);
	CHECK(alloc[a]->Reset());
	CHECK(cl->Reset(alloc[a].Get(), nullptr));
	if (f.kind == D2RT_TRACE)
		frame_trace(f, a);
	else
		frame_present(f, a);
	CHECK(cl->Close());

	CHECK(queue->Wait(fence.Get(), 2ull * n - 1)); // the game's inputs are written
	ID3D12CommandList* lists[] = { cl.Get() };
	queue->ExecuteCommandLists(1, lists);
	CHECK(queue->Signal(fence.Get(), 2ull * n));
	alloc_done[a] = 2ull * n;
}

int WINAPI wWinMain(HINSTANCE, HINSTANCE, LPWSTR, int)
{
	int argc;
	LPWSTR* argv = CommandLineToArgvW(GetCommandLineW(), &argc);
	pid = argc > 1 ? (uint32_t)_wtoi(argv[1]) : 0;
	_wfopen_s(&g_log, L"d2rt.log", L"w");
	if (!g_log)
		return 1;
	logf("d2rt for game process %u\n", pid);
	// The game passes an inherited handle to itself: Game.exe's own DACL refuses OpenProcess, even to its children.
	HANDLE game = gameProc = argc > 2 ? (HANDLE)(uintptr_t)_wcstoui64(argv[2], nullptr, 10) : OpenProcess(SYNCHRONIZE | PROCESS_DUP_HANDLE, FALSE, pid);
	wchar_t name[64];
	swprintf_s(name, L"Local\\D2RT_%u", pid);
	HANDLE map = OpenFileMappingW(FILE_MAP_ALL_ACCESS, FALSE, name);
	sh = map ? (D2RTShared*)MapViewOfFile(map, FILE_MAP_ALL_ACCESS, 0, 0, sizeof(D2RTShared)) : nullptr;
	if (!game || !sh || sh->magic != D2RT_MAGIC || sh->version != D2RT_VERSION) {
		logf("no game to serve (process %p, shared memory %p)\n", game, sh);
		return 1;
	}
	swprintf_s(name, L"Local\\D2RT_%u_go", pid);
	HANDLE go = OpenEventW(SYNCHRONIZE, FALSE, name);
	swprintf_s(name, L"Local\\D2RT_%u_ack", pid);
	HANDLE ack = OpenEventW(EVENT_MODIFY_STATE, FALSE, name);

	init_device();
	ngx_init();
	rt_init();
	status(D2RT_OK_DEVICE | (dlssAvail ? D2RT_OK_DLSS : 0) | (rtAvail ? D2RT_OK_RT : 0), dlssAvail ? "DLSS ready" : "DLSS unavailable: put nvngx_dlss.dll in the game folder");

	uint32_t last = sh->submitted;
	HANDLE waits[2] = { go, game };
	while (!sh->quit) {
		const DWORD w = WaitForMultipleObjects(2, waits, FALSE, 500);
		if (w == WAIT_OBJECT_0 + 1 || sh->quit)
			break;
		if (sh->req_gen != sh->ready_gen && sh->req_w && sh->req_h)
			make_images();
		const uint32_t n = sh->submitted;
		if (n != last && fence) {
			last = n;
			const ULONGLONG t0 = GetTickCount64();
			frame(n);
			if (GetTickCount64() - t0 > 100)
				logf("request %u (%s) took %llu ms\n", n, sh->slot[n % D2RT_SLOTS].kind == D2RT_TRACE ? "trace" : "present", GetTickCount64() - t0);
			sh->acked = n;
			SetEvent(ack);
		}
		if (nr.tried)
			sh->status = (sh->status & ~D2RT_OK_DLSS5) | (nr.ok ? D2RT_OK_DLSS5 : 0);
	}
	logf("exit\n");
	TerminateProcess(GetCurrentProcess(), 0); // ponytail: nothing to save; skips slow NGX / driver teardown
	return 0;
}
