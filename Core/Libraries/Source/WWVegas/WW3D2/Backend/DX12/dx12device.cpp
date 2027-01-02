/*
**	Command & Conquer Generals Zero Hour(tm)
**	Copyright 2026 TheSuperHackers
**
**	This program is free software: you can redistribute it and/or modify
**	it under the terms of the GNU General Public License as published by
**	the Free Software Foundation, either version 3 of the License, or
**	(at your option) any later version.
**
**	This program is distributed in the hope that it will be useful,
**	but WITHOUT ANY WARRANTY; without even the implied warranty of
**	MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
**	GNU General Public License for more details.
**
**	You should have received a copy of the GNU General Public License
**	along with this program.  If not, see <http://www.gnu.org/licenses/>.
*/

// Direct3D 12 device, swap chain, frame synchronization and fixed-function emulation.
//
// Frames: two frame slots, each with a command allocator, a fence value and a linear upload heap
// for per-frame data (constants and dynamic vertex/index buffers). A slot is reused once the GPU
// has finished the frame that last used it. Resources that the GPU may still read are released
// through Release_When_Idle, which waits for the fence of the frame being recorded.
//
// Draws: DX8Wrapper describes each draw with DX12DrawDesc. The fixed-function state picks a
// generated vertex and pixel shader (dx12ffp.h), the vertex format picks an input layout, and
// both shaders and the render states pick a pipeline state. Game shader handles replace the
// generated vertex shader (with an input layout from the Direct3D 8 vertex declaration) or pixel
// shader (compiled per wrapper variant: projection, alpha test, fog) with HLSL ports of the game's
// shaders (dx12gameshaders.h).
//
// Root signature: b0 fixed-function VS constants, b1 fixed-function PS constants, b2 game PS
// constants, b3 game VS constants (root CBVs), then one descriptor table per stage for t0..t7 and
// for s0..s7.
//
// -dx12debug: the debug layer is enabled (GPU-based validation with DX12GBV=1 in the environment) and its messages are
// written to dx12debug.log every frame, together with shader compile errors and failed calls.
//
// Render to texture: Set_Render_Target selects a render target texture (or the back buffer) and a
// depth target (or the default depth buffer, or none). The selection lives outside the command
// list, so every new command list (Begin_Frame, Flush_Frame_And_Wait) binds it again. Pipeline
// states are keyed on the bound target formats. Render and depth target textures track their own
// resource state; Bind_Targets, Bind_Texture, Record_Uploads and Copy_Target_To_Texture move them
// between states as they are used.

#include "WW3D2/Backend/DX12/dx12device.h"
#include "WW3D2/Backend/DX12/dx12ffp.h"
#include "WW3D2/Backend/DX12/dx12gameshaders.h"
#include "WW3D2/Backend/DX12/dx12look.h"
#include "WW3D2/Backend/DX12/dx12resource.h"
#include "WWDebug/wwdebug.h"

#include <windows.h>
#include <d3d12.h>
#include <dxgi1_4.h>
#include <d3dcompiler.h>
#include <wrl/client.h>

#include <algorithm>
#include <atomic>
#include <map>
#include <mutex>
#include <string>
#include <unordered_map>
#include <vector>
#include <stdarg.h>
#include <stdio.h>
#include <string.h>

using Microsoft::WRL::ComPtr;

void DX12Device_Write_SRV(unsigned slot, ID3D12Resource * resource, unsigned dxgi_format, unsigned mip_levels, unsigned component_mapping);

DX12FrameCounters DX12Device_Counters;
bool DX12Device_DebugLayer = false;
bool DX12Device_Stats = false;
bool DX12Device_NoShaderCache = false;
const char * DX12Device_Trail_Object = nullptr;
bool DX12Device_Trail_On = false;

bool DX12Device::Requested = false;
ID3D12Device * DX12Device::Device = nullptr;
unsigned DX12Device::Width = 0;
unsigned DX12Device::Height = 0;
bool DX12Device::WaitForScreen = false;
unsigned long long DX12Device::FrameNumber = 0;

namespace
{

enum
{
	FRAME_COUNT = 2,
	BACK_BUFFER_COUNT = 3,
	// RTV slots 0 .. BACK_BUFFER_COUNT - 1 are the back buffers, DSV slot 0 the default depth buffer.
	// Every W3DShadowTexture (one per projected shadow model) is a render target with an RTV slot.
	RTV_HEAP_SIZE = BACK_BUFFER_COUNT + 1024,
	DSV_HEAP_SIZE = 64,
	SRV_HEAP_SIZE = 16384,
	SAMPLER_HEAP_SIZE = 2048,
	FRAME_MEMORY_SIZE = 32 * 1024 * 1024,
	FRAME_MEMORY_EXTRA_PAGE_SIZE = 4 * 1024 * 1024,
	FRAME_MEMORY_MAX_SIZE = 256 * 1024 * 1024,
	MAX_PENDING_UPLOAD_BYTES = 64 * 1024 * 1024,
	CONSTANT_ALIGNMENT = 256,
	MAX_INPUT_ELEMENTS = 16,

	// Root signature parameters.
	ROOT_VS_CONSTANTS = 0,
	ROOT_PS_CONSTANTS = 1,
	ROOT_GAME_PS_CONSTANTS = 2,
	ROOT_GAME_VS_CONSTANTS = 3,
	ROOT_TEXTURES = 4,
	ROOT_SAMPLERS = ROOT_TEXTURES + DX12_MAX_STAGES,
	ROOT_PARAMETER_COUNT = ROOT_SAMPLERS + DX12_MAX_STAGES,
};

static_assert(DX12_GAME_MAX_INPUTS <= MAX_INPUT_ELEMENTS, "game vertex shader inputs must fit an input layout");

// D3DPRIMITIVETYPE
enum
{
	PRIM_POINTLIST = 1,
	PRIM_LINELIST = 2,
	PRIM_LINESTRIP = 3,
	PRIM_TRIANGLELIST = 4,
	PRIM_TRIANGLESTRIP = 5,
	PRIM_TRIANGLEFAN = 6,
};

// D3DBLEND values that have no Direct3D 12 equivalent.
enum
{
	BLEND_BOTHSRCALPHA = 12,
	BLEND_BOTHINVSRCALPHA = 13,
};

// D3DSTENCILOP_KEEP .. D3DSTENCILOP_DECR and D3DCMP_NEVER .. D3DCMP_ALWAYS have the same values as
// D3D12_STENCIL_OP and D3D12_COMPARISON_FUNC.
enum
{
	STENCILOP_KEEP = 1,
	STENCILOP_DECR = 8,
	CMP_NEVER = 1,
	CMP_ALWAYS = 8,
};

// BoundStencilRef before the first OMSetStencilRef of a command list. References are 8-bit values.
const UINT NO_STENCIL_REF = 0xffffffff;

// DX12DrawDesc::DepthBias is D3DRS_ZBIAS (0..16, larger is closer). One step moves depth by about
// 0.000005 (the usual Direct3D 8 to 9 conversion), which is -84 units of a 24-bit depth buffer.
const int ZBIAS_TO_DEPTH_BIAS = -84;

// dx12debug.log keeps the full text of this many messages per message ID; later ones are counted.
const unsigned DEBUG_LOG_MAX_MESSAGES_PER_ID = 1000;

// End_Frame(false) keeps recording into the frame's command list. After this many in a row without
// a present (render to texture passes while the main scene is skipped, TiVO fast forward), the
// commands are submitted so that one command list does not grow without bound.
const unsigned MAX_FRAME_ENDS_WITHOUT_PRESENT = 16;

struct FramePage
{
	FramePage() : CPU(nullptr), GPU(0), Size(0), Offset(0) {}

	ComPtr<ID3D12Resource> Resource;
	unsigned char * CPU;
	UINT64 GPU;
	unsigned Size;
	unsigned Offset;
};

struct FrameSlot
{
	FrameSlot() : FenceValue(0) {}

	ComPtr<ID3D12CommandAllocator> Allocator;
	UINT64 FenceValue;
	FramePage Memory;
	std::vector<FramePage> Extra;
};

struct PendingUpload
{
	DX12TextureClass * Texture;
	unsigned Level;
	ID3D12Resource * Upload;
	UINT64 Bytes;
};

struct DeferredRelease
{
	UINT64 FenceValue;
	ID3D12Resource * Resource;
	UINT64 PoolKey;		// 0 releases the resource, otherwise it goes to ResourcePool
	UINT64 Bytes;
	unsigned State;
};

struct PooledResource
{
	ID3D12Resource * Resource;
	UINT64 Bytes;
	unsigned State;
};

struct DeferredSlot
{
	UINT64 FenceValue;
	unsigned Slot;
};

// All members are 32-bit so the key has no padding and can be compared with memcmp.
struct PSOKey
{
	unsigned VertexShader;	// ShaderEntry::Id
	unsigned PixelShader;
	unsigned FVF;
	unsigned InputLayout;	// game vertex shader input layout id, 0 = the FVF layout
	unsigned TopologyType;
	unsigned AlphaBlendEnable;
	unsigned SrcBlend;
	unsigned DestBlend;
	unsigned BlendOp;
	unsigned ColorWriteMask;
	unsigned ZEnable;
	unsigned ZWriteEnable;
	unsigned ZFunc;
	unsigned CullMode;
	unsigned FillMode;
	int DepthBias;
	// Stencil, all zero when D3DRS_STENCILENABLE is off. The reference value is not part of the
	// pipeline state; Draw sets it with OMSetStencilRef.
	unsigned StencilEnable;
	unsigned StencilFail;	// D3DSTENCILOP, numbered like D3D12_STENCIL_OP
	unsigned StencilZFail;
	unsigned StencilPass;
	unsigned StencilFunc;	// D3DCMPFUNC, numbered like D3D12_COMPARISON_FUNC
	unsigned StencilReadMask;	// truncated to the 8 bits of the stencil plane
	unsigned StencilWriteMask;
	// DXGI_FORMAT of the bound render target and depth stencil view. Without a depth stencil view
	// (DXGI_FORMAT_UNKNOWN) the depth, stencil and depth bias fields are all zero.
	unsigned RTVFormat;
	unsigned DSVFormat;
};

struct PSOKeyLess
{
	bool operator()(const PSOKey & a, const PSOKey & b) const { return memcmp(&a, &b, sizeof(PSOKey)) < 0; }
};

struct FVFLayout
{
	D3D12_INPUT_ELEMENT_DESC Elements[MAX_INPUT_ELEMENTS];
	unsigned ElementCount;
	unsigned Size;
};

// A generated shader. A failed compile is cached with null Code, so it is reported only once.
struct ShaderEntry
{
	ShaderEntry() : Id(0) {}

	ComPtr<ID3DBlob> Code;
	unsigned Id;
};

template <class Key>
struct FFPKeyHash
{
	size_t operator()(const Key & key) const { return DX12FFP_Hash(&key, sizeof(Key)); }
};

template <class Key>
struct FFPKeyEqual
{
	bool operator()(const Key & a, const Key & b) const { return memcmp(&a, &b, sizeof(Key)) == 0; }
};

typedef std::unordered_map<DX12VSKey, ShaderEntry, FFPKeyHash<DX12VSKey>, FFPKeyEqual<DX12VSKey>> VertexShaderMap;
typedef std::unordered_map<DX12PSKey, ShaderEntry, FFPKeyHash<DX12PSKey>, FFPKeyEqual<DX12PSKey>> PixelShaderMap;

struct GamePSVariantLess
{
	bool operator()(const DX12GamePSVariant & a, const DX12GamePSVariant & b) const { return memcmp(&a, &b, sizeof(a)) < 0; }
};

// Compiled code of one registered game shader: the vertex shader, or each pixel shader variant.
struct GameShaderCache
{
	GameShaderCache() : VertexCompiled(false), Draws(0) {}

	ShaderEntry Vertex;
	bool VertexCompiled;
	unsigned Draws; // draws since the last heartbeat, for -dx12debug
	std::map<DX12GamePSVariant, ShaderEntry, GamePSVariantLess> Pixel;
};

// A game vertex shader input layout; its id is the index plus 1.
struct GameLayout
{
	DX12GameInputLayout Source;
	FVFLayout Layout;
};

ComPtr<IDXGIFactory4> Factory;
ComPtr<IDXGIAdapter1> Adapter;
DXGI_ADAPTER_DESC1 AdapterDesc;
char AdapterName[128];
std::vector<DX12Device::DisplayMode> DisplayModes;
DWORD MainThreadID = 0;
HWND Window = nullptr;

ComPtr<ID3D12Device> D3D;
ComPtr<ID3D12CommandQueue> Queue;
ComPtr<ID3D12Fence> Fence;
HANDLE FenceEvent = nullptr;
UINT64 NextFenceValue = 1;

ComPtr<IDXGISwapChain3> SwapChain;
ComPtr<ID3D12Resource> BackBuffers[BACK_BUFFER_COUNT];
UINT BackBufferIndex = 0;
ComPtr<ID3D12Resource> DepthBuffer;
ComPtr<ID3D12DescriptorHeap> RTVHeap;
ComPtr<ID3D12DescriptorHeap> DSVHeap;
UINT RTVDescriptorSize = 0;
UINT DSVDescriptorSize = 0;
// Render target and depth stencil view slots of render and depth target textures. Guarded by
// ResourceMutex.
unsigned NextRTVSlot = BACK_BUFFER_COUNT;
std::vector<unsigned> FreeRTVSlots;
unsigned NextDSVSlot = 1;
std::vector<unsigned> FreeDSVSlots;
UINT LastPresentedIndex = 0;
bool HasPresented = false;

// Render to texture, main thread only. The selected targets are owned references; a null color
// target is the back buffer. TargetHasDepth says whether the targets bound by Bind_Targets include
// a depth stencil view.
DX12TextureClass * TargetColor = nullptr;
DX12TextureClass * TargetDepth = nullptr;
bool TargetDefaultDepth = true;
bool TargetHasDepth = false;

FrameSlot Frames[FRAME_COUNT];
unsigned FrameIndex = 0;
bool FrameSlotPrepared = false;
bool FrameHasRenderTarget = false;
bool Recording = false;
unsigned FrameEndsWithoutPresent = 0;	// End_Frame(false) calls since the last submit
ComPtr<ID3D12GraphicsCommandList> CommandList;

// Used for uploads outside of frames (white texture, uploads piling up during loading).
ComPtr<ID3D12CommandAllocator> UploadAllocator;
ComPtr<ID3D12GraphicsCommandList> UploadList;

ComPtr<ID3D12DescriptorHeap> SRVHeap;
UINT SRVDescriptorSize = 0;
D3D12_CPU_DESCRIPTOR_HANDLE SRVHeapCPU;
D3D12_GPU_DESCRIPTOR_HANDLE SRVHeapGPU;
std::vector<ID3D12Resource *> SRVSlotResources;	// main thread only, which resource each slot describes
unsigned NextSRVSlot = 1;
std::vector<unsigned> FreeSRVSlots;
std::vector<DeferredSlot> DeferredSRVFrees;

ComPtr<ID3D12DescriptorHeap> SamplerHeap;
UINT SamplerDescriptorSize = 0;
D3D12_CPU_DESCRIPTOR_HANDLE SamplerHeapCPU;
D3D12_GPU_DESCRIPTOR_HANDLE SamplerHeapGPU;
std::map<unsigned, unsigned> SamplerCache;

// The arguments and result of the last Get_Sampler call of each texture stage in Draw. Get_Sampler
// maps the same arguments to the same descriptor for as long as SamplerCache lives, so a stage whose
// arguments did not change reuses the handle without the map lookup. Cleared with SamplerCache.
struct StageSampler
{
	bool Valid;
	unsigned Args[7];	// min, mag, mip filter, address u, v, max anisotropy, min LOD as passed in
	D3D12_GPU_DESCRIPTOR_HANDLE Handle;
};
StageSampler StageSamplers[DX12_MAX_STAGES];

// Guards the fence counter, deferred releases, SRV slot lists and pending uploads.
std::mutex ResourceMutex;
std::vector<DeferredRelease> DeferredReleases;
// Idle resources by kind and size, see Acquire_Upload_Buffer and Acquire_Text_Texture.
std::map<UINT64, std::vector<PooledResource> > ResourcePool;
UINT64 ResourcePoolBytes = 0;
const UINT64 RESOURCE_POOL_MAX_BYTES = 48 * 1024 * 1024;
const UINT64 POOLED_UPLOAD_MIN_SIZE = 64 * 1024;	// a committed resource takes at least this much
const UINT64 POOLED_UPLOAD_MAX_SIZE = 2 * 1024 * 1024;	// the trees need a little more than 1 MB
const unsigned POOLED_TEXT_TEXTURE_MAX_SIZE = 512;
const UINT64 POOL_KEY_TEXTURE = 1ull << 63;
const UINT64 POOL_KEY_VIDEO_MEMORY = 1ull << 62;
std::vector<PendingUpload> PendingUploads;
UINT64 PendingUploadBytes = 0;
std::atomic<bool> HasPendingUploads(false);
// Textures with levels unlocked on the main thread and not uploaded yet, each with a reference.
// Main thread only.
std::vector<DX12TextureClass *> DirtyTextures;
bool UploadingDirtyTextures = false;	// Flush_Dirty_Textures is queueing their uploads

ComPtr<ID3D12RootSignature> RootSignature;
VertexShaderMap VertexShaders;
PixelShaderMap PixelShaders;
unsigned NextShaderId = 1;
std::map<PSOKey, ComPtr<ID3D12PipelineState>, PSOKeyLess> PipelineStates;

// The generated shaders of the last draw. Map elements do not move, so the pointers stay valid
// until the maps are cleared.
DX12VSKey LastVSKey;
DX12PSKey LastPSKey;
const ShaderEntry * LastVertexShader = nullptr;
const ShaderEntry * LastPixelShader = nullptr;

// Game shaders, by registry number, and their input layouts.
std::vector<GameShaderCache> GameShaderCaches;
std::vector<GameLayout> GameLayouts;
bool ColorVertexFormatSupported = true;		// DXGI_FORMAT_B8G8R8A8_UNORM in vertex buffers, for D3DVSDT_D3DCOLOR

// -dx12debug
FILE * DebugLog = nullptr;
bool DebugLogStarted = false;
char DebugLogDirectory[MAX_PATH] = "";	// DX12Device_Set_Debug_Log_Directory; empty is the current directory
char DebugLogPath[MAX_PATH] = "";		// the file the first open in this process used
std::mutex DebugLogMutex;
ComPtr<ID3D12InfoQueue> InfoQueue;
std::map<unsigned, unsigned> DebugMessageCounts;
UINT64 DebugMessagesDiscarded = 0;
// Render-to-texture activity since the last heartbeat, for the log.
unsigned DebugTargetSelects = 0;
unsigned DebugTargetCopies = 0;

ComPtr<ID3D12Resource> WhiteTexture;

// Performance counters (dx12device.h). Counters is the frame being built; it is folded into the
// period totals at each present and written at the heartbeat.
enum { LONG_FRAME_LIMITS = 4 };
const double LongFrameLimitMs[LONG_FRAME_LIMITS] = { 33.4, 50.0, 100.0, 250.0 };
const double StatsFrameLogMs = 50.0;	// -dx12stats writes a line for each frame at least this long

struct CounterPeriod
{
	CounterPeriod() { memset(this, 0, sizeof(*this)); }

	unsigned Frames;
	DX12FrameCounters Sum;
	DX12FrameCounters Max;			// the largest single frame value of each counter
	// Frame times, present to present.
	unsigned long long FrameTicks;
	unsigned long long MaxFrameTicks;
	unsigned LongFrames[LONG_FRAME_LIMITS];		// frames longer than LongFrameLimitMs
	unsigned long long LostTicks;				// the time of each frame beyond the first limit
	DX12FrameCounters LongSum;		// the counters of the frames longer than the first limit
};
CounterPeriod CountersPeriod;
UINT64 LastFoldTicks = 0;		// when the last presented frame was folded; 0 before the first

// -dx12stats
FILE * StatsLog = nullptr;
bool StatsLogStarted = false;
UINT64 StatsLogStartTicks = 0;

// Gamma (brightness option), applied as a final color curve on the presented back buffer. The ramp is
// kept without a device too, so a ramp set before the device exists still applies.
unsigned short GammaRamp[3][256];
bool GammaRampIsIdentity = true;
bool GammaLUTDirty = false;
ComPtr<ID3D12RootSignature> GammaRootSignature;
ComPtr<ID3D12PipelineState> GammaPipelineState;
ComPtr<ID3D12Resource> GammaLUT;			// 256x1 R16G16B16A16_UNORM, PIXEL_SHADER_RESOURCE between passes
unsigned GammaLUTSlot = 0;
ComPtr<ID3D12Resource> GammaScratch;		// copy of the back buffer, PIXEL_SHADER_RESOURCE between passes
unsigned GammaScratchSlot = 0;
unsigned GammaScratchWidth = 0;
unsigned GammaScratchHeight = 0;
bool GammaFailed = false;					// setting up the pass failed; the curve is not applied until the ramp changes

D3D12_VIEWPORT CurrentViewport;
D3D12_RECT CurrentScissor;

// Per-frame command list state, reset by Begin_Frame.
ID3D12PipelineState * BoundPipelineState = nullptr;
D3D_PRIMITIVE_TOPOLOGY BoundTopology = D3D_PRIMITIVE_TOPOLOGY_UNDEFINED;
UINT BoundStencilRef = NO_STENCIL_REF;

// The root arguments and input assembler views that Draw bound on the command list being recorded,
// so a draw sets only what changed. Everything that can make them undefined calls
// Invalidate_Draw_Bindings: Restore_Command_List_State (a reset command list and every
// SetGraphicsRootSignature / SetDescriptorHeaps of the main root signature), the gamma pass (its own
// root signature and pipeline) and Release_All. A GPU address or descriptor handle within one command
// list always names the same data: frame memory is a bump allocator that is only reset with the
// frame slot, and descriptor slots are freed only after the GPU is done with them.
const UINT64 UNBOUND = ~0ull;
UINT64 BoundRootCBV[ROOT_TEXTURES];					// ROOT_VS_CONSTANTS .. ROOT_GAME_VS_CONSTANTS
UINT64 BoundRootTable[2 * DX12_MAX_STAGES];			// ROOT_TEXTURES .. ROOT_SAMPLERS + DX12_MAX_STAGES - 1
D3D12_VERTEX_BUFFER_VIEW BoundVertexView;
D3D12_INDEX_BUFFER_VIEW BoundIndexView;
bool BoundVertexViewValid = false;
bool BoundIndexViewValid = false;

void Invalidate_Draw_Bindings()
{
	for (unsigned i = 0; i < ROOT_TEXTURES; ++i)
	{
		BoundRootCBV[i] = UNBOUND;
	}
	for (unsigned i = 0; i < 2 * DX12_MAX_STAGES; ++i)
	{
		BoundRootTable[i] = UNBOUND;
	}
	BoundVertexViewValid = false;
	BoundIndexViewValid = false;
}
DX12VSConstants LastVSConstants;
UINT64 LastVSConstantsGPU = 0;
DX12PSConstants LastPSConstants;
UINT64 LastPSConstantsGPU = 0;
DX12GameVSConstants LastGameVSConstants;
UINT64 LastGameVSConstantsGPU = 0;
DX12GamePSConstants LastGamePSConstants;
UINT64 LastGamePSConstantsGPU = 0;

// Bound for stages whose sampler no shader reads. Valid while the sampler heap exists.
D3D12_GPU_DESCRIPTOR_HANDLE DefaultSampler;

bool LoggedTriangleFan = false;
bool LoggedIndexOverflow = false;
bool LoggedVertexOverflow = false;
bool LoggedSamplerHeapFull = false;
bool LoggedRTVHeapFull = false;		// guarded by ResourceMutex
bool LoggedDSVHeapFull = false;		// guarded by ResourceMutex
bool LoggedGameLayoutStride = false;
unsigned LastBadFVF = 0;

// d3d12.dll, dxgi.dll and d3dcompiler_47.dll are loaded at run time so that the game still starts
// on systems without them when Direct3D 12 is not requested.
typedef HRESULT (WINAPI * CreateDXGIFactory2Func)(UINT flags, REFIID riid, void ** factory);

PFN_D3D12_CREATE_DEVICE D3D12CreateDeviceFunc = nullptr;
PFN_D3D12_SERIALIZE_ROOT_SIGNATURE D3D12SerializeRootSignatureFunc = nullptr;
PFN_D3D12_GET_DEBUG_INTERFACE D3D12GetDebugInterfaceFunc = nullptr;
CreateDXGIFactory2Func CreateDXGIFactory2Func_ = nullptr;
pD3DCompile D3DCompileFunc = nullptr;
typedef HRESULT (WINAPI * D3DCreateBlobFuncType)(SIZE_T size, ID3DBlob ** blob);
D3DCreateBlobFuncType D3DCreateBlobFunc = nullptr;
// Identifies the loaded d3dcompiler_47.dll for the shader cache key: its file version when it can be
// read, and the PE header's time stamp, image size and checksum.
std::string CompilerIdentity;

#include "WW3D2/Backend/DX12/dx12trail.h"

void Read_Compiler_Identity(HMODULE compiler)
{
	char identity[256];
	identity[0] = '\0';

	const unsigned char * base = (const unsigned char *)compiler;
	const IMAGE_DOS_HEADER * dos = (const IMAGE_DOS_HEADER *)base;
	if (dos->e_magic == IMAGE_DOS_SIGNATURE)
	{
		const IMAGE_NT_HEADERS * nt = (const IMAGE_NT_HEADERS *)(base + dos->e_lfanew);
		if (nt->Signature == IMAGE_NT_SIGNATURE)
		{
			snprintf(identity, sizeof(identity), "pe=%08lx,%08lx,%08lx", (unsigned long)nt->FileHeader.TimeDateStamp,
				(unsigned long)nt->OptionalHeader.SizeOfImage, (unsigned long)nt->OptionalHeader.CheckSum);
		}
	}
	CompilerIdentity = identity;

	// The file version, through version.dll loaded at run time (version.lib is not linked).
	char path[MAX_PATH];
	HMODULE version = LoadLibraryA("version.dll");
	if (version && GetModuleFileNameA(compiler, path, sizeof(path)) != 0)
	{
		typedef DWORD (WINAPI * SizeFunc)(LPCSTR, LPDWORD);
		typedef BOOL (WINAPI * InfoFunc)(LPCSTR, DWORD, DWORD, LPVOID);
		typedef BOOL (WINAPI * QueryFunc)(LPCVOID, LPCSTR, LPVOID *, PUINT);
		SizeFunc get_size = (SizeFunc)GetProcAddress(version, "GetFileVersionInfoSizeA");
		InfoFunc get_info = (InfoFunc)GetProcAddress(version, "GetFileVersionInfoA");
		QueryFunc query = (QueryFunc)GetProcAddress(version, "VerQueryValueA");
		DWORD handle = 0;
		const DWORD size = get_size ? get_size(path, &handle) : 0;
		if (size != 0 && get_info && query)
		{
			std::vector<unsigned char> data(size);
			VS_FIXEDFILEINFO * info = nullptr;
			UINT info_size = 0;
			if (get_info(path, 0, size, data.data()) && query(data.data(), "\\", (LPVOID *)&info, &info_size) && info && info_size >= sizeof(VS_FIXEDFILEINFO))
			{
				char text[64];
				snprintf(text, sizeof(text), ",file=%lu.%lu.%lu.%lu",
					(unsigned long)HIWORD(info->dwFileVersionMS), (unsigned long)LOWORD(info->dwFileVersionMS),
					(unsigned long)HIWORD(info->dwFileVersionLS), (unsigned long)LOWORD(info->dwFileVersionLS));
				CompilerIdentity += text;
			}
		}
	}
	if (version)
	{
		FreeLibrary(version);
	}
}

// DX12Device::Get_Failure_Reason: the first failure since Init.
char FailureReason[256] = "";
DX12Device::FailureKind LastFailureKind = DX12Device::FAILURE_LATER;
int TestFailInit = -1;	// DX12Device::Test_Fail_Init
int TestRefuseAdapter = -1;	// DX12Device::Test_Refuse_Adapter
std::vector<DX12Device::ListedAdapter> ListedAdapters;	// DX12Device::Get_Listed_Adapters
void (*StartLostHandler)() = nullptr;	// DX12Device::Set_Start_Lost_Handler

void Set_Failure_Reason(const char * format, ...)
{
	if (FailureReason[0] != '\0')
	{
		return;
	}
	va_list args;
	va_start(args, format);
	vsnprintf(FailureReason, sizeof(FailureReason), format, args);
	va_end(args);
}

bool Load_Libraries()
{
	HMODULE d3d12 = LoadLibraryA("d3d12.dll");
	HMODULE dxgi = LoadLibraryA("dxgi.dll");
	HMODULE compiler = LoadLibraryA("d3dcompiler_47.dll");
	if (d3d12 == nullptr || dxgi == nullptr || compiler == nullptr)
	{
		Set_Failure_Reason("%s could not be loaded", d3d12 == nullptr ? "d3d12.dll" : (dxgi == nullptr ? "dxgi.dll" : "d3dcompiler_47.dll"));
		WWDEBUG_SAY(("DX12: missing d3d12.dll, dxgi.dll or d3dcompiler_47.dll"));
		return false;
	}

	D3D12CreateDeviceFunc = (PFN_D3D12_CREATE_DEVICE)GetProcAddress(d3d12, "D3D12CreateDevice");
	D3D12SerializeRootSignatureFunc = (PFN_D3D12_SERIALIZE_ROOT_SIGNATURE)GetProcAddress(d3d12, "D3D12SerializeRootSignature");
	D3D12GetDebugInterfaceFunc = (PFN_D3D12_GET_DEBUG_INTERFACE)GetProcAddress(d3d12, "D3D12GetDebugInterface");
	CreateDXGIFactory2Func_ = (CreateDXGIFactory2Func)GetProcAddress(dxgi, "CreateDXGIFactory2");
	D3DCompileFunc = (pD3DCompile)GetProcAddress(compiler, "D3DCompile");
	D3DCreateBlobFunc = (D3DCreateBlobFuncType)GetProcAddress(compiler, "D3DCreateBlob");
	Read_Compiler_Identity(compiler);
	if (D3D12CreateDeviceFunc == nullptr || D3D12SerializeRootSignatureFunc == nullptr
		|| CreateDXGIFactory2Func_ == nullptr || D3DCompileFunc == nullptr)
	{
		Set_Failure_Reason("d3d12.dll, dxgi.dll or d3dcompiler_47.dll lacks a required function");
		WWDEBUG_SAY(("DX12: d3d12.dll, dxgi.dll or d3dcompiler_47.dll lacks a required entry point"));
		return false;
	}
	return true;
}

bool Is_Main_Thread()
{
	return GetCurrentThreadId() == MainThreadID;
}

// Appends a line to dx12debug.log when -dx12debug opened it.
void Debug_Log(const char * format, ...)
{
	std::lock_guard<std::mutex> lock(DebugLogMutex);
	if (!DebugLog)
	{
		return;
	}
	va_list args;
	va_start(args, format);
	vfprintf(DebugLog, format, args);
	va_end(args);
	fputc('\n', DebugLog);
}

// The first open in a process starts a new log, later ones (after a device shutdown) append to the
// same file. The log goes to the directory set with DX12Device_Set_Debug_Log_Directory (the user
// data directory), or to the current directory when none was set or the file cannot be created
// there. Its first line is its full path.
void Open_Debug_Log()
{
	std::lock_guard<std::mutex> lock(DebugLogMutex);
	if (DebugLog)
	{
		return;
	}
	if (DebugLogStarted)
	{
		DebugLog = fopen(DebugLogPath, "a");
	}
	else
	{
		const size_t length = strlen(DebugLogDirectory);
		if (length != 0)
		{
			const char last = DebugLogDirectory[length - 1];
			const char * separator = (last == '\\' || last == '/') ? "" : "\\";
			int written = snprintf(DebugLogPath, sizeof(DebugLogPath), "%s%sdx12debug.log", DebugLogDirectory, separator);
			if (written > 0 && written < (int)sizeof(DebugLogPath))
			{
				DebugLog = fopen(DebugLogPath, "w");
			}
		}
		if (!DebugLog)
		{
			snprintf(DebugLogPath, sizeof(DebugLogPath), "dx12debug.log");
			DebugLog = fopen(DebugLogPath, "w");
		}
		// Appends after a device shutdown go to this file even if the current directory changes.
		char full_path[MAX_PATH];
		DWORD full_length = GetFullPathNameA(DebugLogPath, MAX_PATH, full_path, nullptr);
		if (full_length != 0 && full_length < MAX_PATH)
		{
			snprintf(DebugLogPath, sizeof(DebugLogPath), "%s", full_path);
		}
	}
	if (!DebugLog)
	{
		WWDEBUG_SAY(("DX12: could not open %s", DebugLogPath));
		return;
	}
	fprintf(DebugLog, "dx12debug.log: %s\n", DebugLogPath);
	fflush(DebugLog);
	DebugLogStarted = true;
	DebugMessageCounts.clear();
	DebugMessagesDiscarded = 0;
}

const char * Severity_Name(D3D12_MESSAGE_SEVERITY severity)
{
	switch (severity)
	{
	case D3D12_MESSAGE_SEVERITY_CORRUPTION: return "CORRUPTION";
	case D3D12_MESSAGE_SEVERITY_ERROR: return "ERROR";
	case D3D12_MESSAGE_SEVERITY_WARNING: return "WARNING";
	case D3D12_MESSAGE_SEVERITY_INFO: return "INFO";
	case D3D12_MESSAGE_SEVERITY_MESSAGE: return "MESSAGE";
	default: return "UNKNOWN";
	}
}

// Moves the debug layer messages to dx12debug.log and flushes it. Main thread only.
void Flush_Debug_Messages()
{
	if (InfoQueue)
	{
		// Re-read the count so messages stored by other threads meanwhile are not cleared unlogged.
		std::vector<char> buffer;
		for (UINT64 i = 0; i < InfoQueue->GetNumStoredMessages(); ++i)
		{
			SIZE_T length = 0;
			if (FAILED(InfoQueue->GetMessage(i, nullptr, &length)) || length < sizeof(D3D12_MESSAGE))
			{
				continue;
			}
			buffer.resize(length);
			D3D12_MESSAGE * message = reinterpret_cast<D3D12_MESSAGE *>(&buffer[0]);
			if (FAILED(InfoQueue->GetMessage(i, message, &length)))
			{
				continue;
			}

			unsigned & seen = DebugMessageCounts[(unsigned)message->ID];
			++seen;
			if (seen <= DEBUG_LOG_MAX_MESSAGES_PER_ID)
			{
				Debug_Log("frame %llu: %s #%d: %s", DX12Device::Get_Frame_Number(), Severity_Name(message->Severity),
					(int)message->ID, message->pDescription ? message->pDescription : "");
			}
			if (seen == DEBUG_LOG_MAX_MESSAGES_PER_ID)
			{
				Debug_Log("frame %llu: message #%d logged %u times, further ones are only counted",
					DX12Device::Get_Frame_Number(), (int)message->ID, seen);
			}
		}

		UINT64 discarded = InfoQueue->GetNumMessagesDiscardedByMessageCountLimit();
		if (discarded > DebugMessagesDiscarded)
		{
			Debug_Log("frame %llu: %llu messages were discarded by the message count limit", DX12Device::Get_Frame_Number(), discarded - DebugMessagesDiscarded);
		}
		InfoQueue->ClearStoredMessages();
		DebugMessagesDiscarded = InfoQueue->GetNumMessagesDiscardedByMessageCountLimit();
	}

	std::lock_guard<std::mutex> lock(DebugLogMutex);
	if (DebugLog)
	{
		fflush(DebugLog);
	}
}

void Close_Debug_Log()
{
	for (std::map<unsigned, unsigned>::const_iterator it = DebugMessageCounts.begin(); it != DebugMessageCounts.end(); ++it)
	{
		if (it->second > DEBUG_LOG_MAX_MESSAGES_PER_ID)
		{
			Debug_Log("message #%d occurred %u times in total", (int)it->first, it->second);
		}
	}
	Debug_Log("shutdown");

	std::lock_guard<std::mutex> lock(DebugLogMutex);
	if (DebugLog)
	{
		fclose(DebugLog);
		DebugLog = nullptr;
	}
}

// Writes dx12debug.log to disk now, on the main thread with the pending debug layer messages, so
// that a crash after an error does not lose its last lines.
void Flush_Debug_Log_Now()
{
	if (Is_Main_Thread())
	{
		Flush_Debug_Messages();
		return;
	}
	std::lock_guard<std::mutex> lock(DebugLogMutex);
	if (DebugLog)
	{
		fflush(DebugLog);
	}
}

void Log_Failure(const char * what, HRESULT hr)
{
	Set_Failure_Reason("%s failed (0x%08x)", what, (unsigned)hr);
	WWDEBUG_SAY(("DX12: %s failed (0x%08x)", what, (unsigned)hr));
	Debug_Log("frame %llu: %s failed (0x%08x)", DX12Device::Get_Frame_Number(), what, (unsigned)hr);
	if ((hr == DXGI_ERROR_DEVICE_REMOVED || hr == DXGI_ERROR_DEVICE_RESET) && D3D)
	{
		WWDEBUG_SAY(("DX12: device removed, reason 0x%08x", (unsigned)D3D->GetDeviceRemovedReason()));
		Debug_Log("device removed, reason 0x%08x", (unsigned)D3D->GetDeviceRemovedReason());
	}
	Flush_Debug_Log_Now();
	DX12Device::Check_Start_Lost();
}

D3D12_RESOURCE_BARRIER Make_Transition(ID3D12Resource * resource, D3D12_RESOURCE_STATES before, D3D12_RESOURCE_STATES after)
{
	D3D12_RESOURCE_BARRIER barrier;
	memset(&barrier, 0, sizeof(barrier));
	barrier.Type = D3D12_RESOURCE_BARRIER_TYPE_TRANSITION;
	barrier.Flags = D3D12_RESOURCE_BARRIER_FLAG_NONE;
	barrier.Transition.pResource = resource;
	barrier.Transition.Subresource = D3D12_RESOURCE_BARRIER_ALL_SUBRESOURCES;
	barrier.Transition.StateBefore = before;
	barrier.Transition.StateAfter = after;
	return barrier;
}

void Transition(ID3D12GraphicsCommandList * list, ID3D12Resource * resource, D3D12_RESOURCE_STATES before, D3D12_RESOURCE_STATES after)
{
	++DX12Device_Counters.Barriers;
	D3D12_RESOURCE_BARRIER barrier = Make_Transition(resource, before, after);
	list->ResourceBarrier(1, &barrier);
}

ComPtr<ID3D12Resource> Create_Upload_Buffer(UINT64 size)
{
	D3D12_HEAP_PROPERTIES heap;
	memset(&heap, 0, sizeof(heap));
	heap.Type = D3D12_HEAP_TYPE_UPLOAD;

	D3D12_RESOURCE_DESC desc;
	memset(&desc, 0, sizeof(desc));
	desc.Dimension = D3D12_RESOURCE_DIMENSION_BUFFER;
	desc.Width = size;
	desc.Height = 1;
	desc.DepthOrArraySize = 1;
	desc.MipLevels = 1;
	desc.Format = DXGI_FORMAT_UNKNOWN;
	desc.SampleDesc.Count = 1;
	desc.Layout = D3D12_TEXTURE_LAYOUT_ROW_MAJOR;

	ComPtr<ID3D12Resource> resource;
	HRESULT hr = D3D->CreateCommittedResource(&heap, D3D12_HEAP_FLAG_NONE, &desc, D3D12_RESOURCE_STATE_GENERIC_READ, nullptr, IID_PPV_ARGS(&resource));
	if (FAILED(hr))
	{
		Log_Failure("CreateCommittedResource (upload buffer)", hr);
		return nullptr;
	}
	return resource;
}

bool Create_Frame_Page(unsigned size, FramePage & page)
{
	page = FramePage();
	page.Resource = Create_Upload_Buffer(size);
	if (!page.Resource)
	{
		return false;
	}

	D3D12_RANGE no_read = { 0, 0 };
	void * cpu = nullptr;
	HRESULT hr = page.Resource->Map(0, &no_read, &cpu);
	if (FAILED(hr))
	{
		Log_Failure("Map (frame memory)", hr);
		page = FramePage();
		return false;
	}

	page.CPU = static_cast<unsigned char *>(cpu);
	page.GPU = page.Resource->GetGPUVirtualAddress();
	page.Size = size;
	page.Offset = 0;
	return true;
}

ComPtr<ID3D12DescriptorHeap> Create_Descriptor_Heap(D3D12_DESCRIPTOR_HEAP_TYPE type, unsigned count, bool shader_visible)
{
	D3D12_DESCRIPTOR_HEAP_DESC desc;
	memset(&desc, 0, sizeof(desc));
	desc.Type = type;
	desc.NumDescriptors = count;
	desc.Flags = shader_visible ? D3D12_DESCRIPTOR_HEAP_FLAG_SHADER_VISIBLE : D3D12_DESCRIPTOR_HEAP_FLAG_NONE;

	ComPtr<ID3D12DescriptorHeap> heap;
	HRESULT hr = D3D->CreateDescriptorHeap(&desc, IID_PPV_ARGS(&heap));
	if (FAILED(hr))
	{
		Log_Failure("CreateDescriptorHeap", hr);
		return nullptr;
	}
	return heap;
}

UINT64 Signal_Queue()
{
	UINT64 value;
	{
		std::lock_guard<std::mutex> lock(ResourceMutex);
		value = NextFenceValue++;
	}
	HRESULT hr = Queue->Signal(Fence.Get(), value);
	if (FAILED(hr))
	{
		Log_Failure("Signal", hr);
	}
	return value;
}

UINT64 Query_Ticks()
{
	LARGE_INTEGER ticks;
	QueryPerformanceCounter(&ticks);
	return (UINT64)ticks.QuadPart;
}

// Counts the waits that block, with their time, by site.
struct Fence_Wait_Counter
{
	Fence_Wait_Counter(unsigned site) : Site(site), Start(Query_Ticks()) { ++DX12Device_Counters.FenceWaits[site]; }
	~Fence_Wait_Counter() { DX12Device_Counters.FenceWaitTicks[Site] += Query_Ticks() - Start; }
	unsigned Site;
	UINT64 Start;
};

void Wait_For_Fence(UINT64 value, unsigned site = DX12_WAIT_OTHER)
{
	if (value == 0 || !Fence || Fence->GetCompletedValue() >= value)
	{
		return;
	}
	Fence_Wait_Counter counter(site);

	// The event may still be signaled from an earlier wait that timed out, so the completed value,
	// not the event, decides when the wait is over. Wait in steps so that a removed device cannot
	// hang the game.
	while (Fence->GetCompletedValue() < value)
	{
		if (FAILED(Fence->SetEventOnCompletion(value, FenceEvent)))
		{
			return;
		}
		if (WaitForSingleObject(FenceEvent, 2000) != WAIT_TIMEOUT)
		{
			continue;
		}
		HRESULT reason = D3D->GetDeviceRemovedReason();
		if (reason != S_OK)
		{
			Log_Failure("Wait_For_Fence", reason);
			return;
		}
		WWDEBUG_SAY(("DX12: still waiting for the GPU (fence %u)", (unsigned)value));
	}
}

// Main thread only.
void Process_Deferred()
{
	if (!Fence)
	{
		return;
	}

	UINT64 completed = Fence->GetCompletedValue();
	std::vector<ID3D12Resource *> release;
	{
		std::lock_guard<std::mutex> lock(ResourceMutex);

		size_t keep = 0;
		for (size_t i = 0; i < DeferredReleases.size(); ++i)
		{
			if (DeferredReleases[i].FenceValue <= completed)
			{
				const DeferredRelease & idle = DeferredReleases[i];
				if (idle.PoolKey != 0 && ResourcePoolBytes + idle.Bytes <= RESOURCE_POOL_MAX_BYTES)
				{
					PooledResource pooled = { idle.Resource, idle.Bytes, idle.State };
					ResourcePool[idle.PoolKey].push_back(pooled);
					ResourcePoolBytes += idle.Bytes;
				}
				else
				{
					release.push_back(idle.Resource);
				}
			}
			else
				DeferredReleases[keep++] = DeferredReleases[i];
		}
		DeferredReleases.resize(keep);

		keep = 0;
		for (size_t i = 0; i < DeferredSRVFrees.size(); ++i)
		{
			if (DeferredSRVFrees[i].FenceValue <= completed)
			{
				unsigned slot = DeferredSRVFrees[i].Slot;
				SRVSlotResources[slot] = nullptr;
				FreeSRVSlots.push_back(slot);
			}
			else
			{
				DeferredSRVFrees[keep++] = DeferredSRVFrees[i];
			}
		}
		DeferredSRVFrees.resize(keep);
	}

	for (size_t i = 0; i < release.size(); ++i)
	{
		release[i]->Release();
	}
}

// Waits until the GPU is done with the current frame slot and resets its memory. A slot whose
// memory overflowed into extra pages gets one bigger page instead.
void Prepare_Frame_Slot()
{
	if (FrameSlotPrepared)
	{
		return;
	}

	FrameSlot & frame = Frames[FrameIndex];
	Wait_For_Fence(frame.FenceValue, DX12_WAIT_FRAME_SLOT);

	if (!frame.Extra.empty() || !frame.Memory.Resource)
	{
		UINT64 total = frame.Memory.Size;
		for (size_t i = 0; i < frame.Extra.size(); ++i)
		{
			total += frame.Extra[i].Size;
		}
		frame.Extra.clear();

		if (total < FRAME_MEMORY_SIZE)
			total = FRAME_MEMORY_SIZE;
		if (total > FRAME_MEMORY_MAX_SIZE)
			total = FRAME_MEMORY_MAX_SIZE;

		if (total != frame.Memory.Size || !frame.Memory.Resource)
		{
			FramePage page;
			if (Create_Frame_Page((unsigned)total, page))
			{
				frame.Memory = page;
			}
		}
	}

	frame.Memory.Offset = 0;
	FrameSlotPrepared = true;
}

// Uploads the dirty levels of the textures in DirtyTextures (queues their copies). Main thread only.
void Flush_Dirty_Textures()
{
	if (DirtyTextures.empty() || UploadingDirtyTextures)
	{
		return;
	}
	std::vector<DX12TextureClass *> textures;
	textures.swap(DirtyTextures);
	UploadingDirtyTextures = true;
	for (size_t i = 0; i < textures.size(); ++i)
	{
		if (textures[i]->Upload_Dirty_Levels())
		{
			// A dirty level is still locked; keep the reference for the next flush.
			DirtyTextures.push_back(textures[i]);
		}
		else
		{
			textures[i]->Release_Ref();
		}
	}
	UploadingDirtyTextures = false;
}

// Records the queued texture uploads into list. Main thread only.
void Record_Uploads(ID3D12GraphicsCommandList * list)
{
	Flush_Dirty_Textures();
	if (!HasPendingUploads.load())
	{
		return;
	}
	DX12StatsScope stats_scope(DX12Device_Counters.UploadRecordTicks);

	std::vector<PendingUpload> uploads;
	{
		std::lock_guard<std::mutex> lock(ResourceMutex);
		uploads.swap(PendingUploads);
		PendingUploadBytes = 0;
		HasPendingUploads = false;
	}

	Trail_Operation("texture uploads", list == UploadList.Get() ? TrailUploadList.Get() : TrailList.Get());
	std::vector<D3D12_RESOURCE_BARRIER> barriers;
	for (size_t i = 0; i < uploads.size(); ++i)
	{
		DX12TextureClass * texture = uploads[i].Texture;
		ID3D12Resource * resource = texture->Peek_Resource();
		if (resource && texture->Get_State() != (unsigned)D3D12_RESOURCE_STATE_COPY_DEST)
		{
			barriers.push_back(Make_Transition(resource, (D3D12_RESOURCE_STATES)texture->Get_State(), D3D12_RESOURCE_STATE_COPY_DEST));
			texture->Set_State(D3D12_RESOURCE_STATE_COPY_DEST);
		}
		// Uploads replace whole levels, which initializes a render target as a clear would.
		texture->Set_Initialized();
	}
	if (!barriers.empty())
	{
		list->ResourceBarrier((UINT)barriers.size(), &barriers[0]);
		DX12Device_Counters.Barriers += barriers.size();
	}

	for (size_t i = 0; i < uploads.size(); ++i)
	{
		DX12TextureClass * texture = uploads[i].Texture;
		ID3D12Resource * resource = texture->Peek_Resource();
		if (resource)
		{
			D3D12_RESOURCE_DESC desc = resource->GetDesc();
			if (uploads[i].Level < desc.MipLevels)
			{
				D3D12_TEXTURE_COPY_LOCATION dst;
				memset(&dst, 0, sizeof(dst));
				dst.pResource = resource;
				dst.Type = D3D12_TEXTURE_COPY_TYPE_SUBRESOURCE_INDEX;
				dst.SubresourceIndex = uploads[i].Level;

				D3D12_TEXTURE_COPY_LOCATION src;
				memset(&src, 0, sizeof(src));
				src.pResource = uploads[i].Upload;
				src.Type = D3D12_TEXTURE_COPY_TYPE_PLACED_FOOTPRINT;
				D3D->GetCopyableFootprints(&desc, uploads[i].Level, 1, 0, &src.PlacedFootprint, nullptr, nullptr, nullptr);

				list->CopyTextureRegion(&dst, 0, 0, 0, &src, nullptr);
			}
		}

		DX12Device::Recycle_Upload_Buffer(uploads[i].Upload);
		texture->Release_Ref();
	}
}

// Records and executes the pending uploads in a standalone command list and waits for them.
// Main thread only, and only outside a frame so the copies stay in submission order.
void Execute_Uploads_Now()
{
	if (Recording || (!HasPendingUploads.load() && DirtyTextures.empty()))
	{
		return;
	}
	DX12StatsScope stats_scope(DX12Device_Counters.UploadExecuteTicks);
	++DX12Device_Counters.UploadExecutes;

	if (FAILED(UploadAllocator->Reset()) || FAILED(UploadList->Reset(UploadAllocator.Get(), nullptr)))
	{
		WWDEBUG_SAY(("DX12: could not reset the upload command list"));
		return;
	}

	Record_Uploads(UploadList.Get());

	Trail_End_List(TrailUploadList.Get());
	HRESULT hr = UploadList->Close();
	if (SUCCEEDED(hr))
	{
		ID3D12CommandList * lists[] = { UploadList.Get() };
		Queue->ExecuteCommandLists(1, lists);
		TrailSubmitted = TrailNumber;
	}
	else
	{
		Log_Failure("Close (upload list)", hr);
	}

	Wait_For_Fence(Signal_Queue(), DX12_WAIT_UPLOADS);
	Process_Deferred();
}

void Ensure_Recording()
{
	if (!Recording)
	{
		DX12Device::Begin_Frame();
	}
}

unsigned Target_Width()
{
	return TargetColor ? TargetColor->Get_Width() : DX12Device::Get_Width();
}

unsigned Target_Height()
{
	return TargetColor ? TargetColor->Get_Height() : DX12Device::Get_Height();
}

D3D12_CPU_DESCRIPTOR_HANDLE RTV_Handle(unsigned slot)
{
	D3D12_CPU_DESCRIPTOR_HANDLE handle = RTVHeap->GetCPUDescriptorHandleForHeapStart();
	handle.ptr += (SIZE_T)slot * RTVDescriptorSize;
	return handle;
}

D3D12_CPU_DESCRIPTOR_HANDLE DSV_Handle(unsigned slot)
{
	D3D12_CPU_DESCRIPTOR_HANDLE handle = DSVHeap->GetCPUDescriptorHandleForHeapStart();
	handle.ptr += (SIZE_T)slot * DSVDescriptorSize;
	return handle;
}

D3D12_CPU_DESCRIPTOR_HANDLE Current_RTV()
{
	return TargetColor ? RTV_Handle(TargetColor->Get_RTV_Slot()) : RTV_Handle(BackBufferIndex);
}

// The depth stencil view for the current color target: the selected depth target, or the default
// depth buffer when use_default_depth was set. Like Direct3D 8, a depth buffer smaller than the
// color target cannot be used, and there is none. depth_texture is set to the depth target texture,
// or null for the default depth buffer and for none.
bool Current_DSV(D3D12_CPU_DESCRIPTOR_HANDLE & dsv, DX12TextureClass ** depth_texture)
{
	const unsigned width = Target_Width();
	const unsigned height = Target_Height();
	*depth_texture = nullptr;
	if (TargetDepth)
	{
		if (TargetDepth->Get_Width() < width || TargetDepth->Get_Height() < height)
		{
			return false;
		}
		dsv = DSV_Handle(TargetDepth->Get_DSV_Slot());
		*depth_texture = TargetDepth;
		return true;
	}
	if (!TargetDefaultDepth || !DepthBuffer || DX12Device::Get_Width() < width || DX12Device::Get_Height() < height)
	{
		return false;
	}
	dsv = DSV_Handle(0);
	return true;
}

void Ensure_State(DX12TextureClass * texture, D3D12_RESOURCE_STATES state)
{
	if (texture->Get_State() != (unsigned)state)
	{
		Transition(CommandList.Get(), texture->Peek_Resource(), (D3D12_RESOURCE_STATES)texture->Get_State(), state);
		texture->Set_State(state);
	}
}

// Clears a render or depth target that has not been drawn into yet, so that it never shows
// uninitialized memory. Recording only.
void Initialize_Target(DX12TextureClass * texture)
{
	if (!texture->Needs_Initial_Clear() || !texture->Peek_Resource())
	{
		return;
	}
	if (texture->Is_Render_Target())
	{
		Ensure_State(texture, D3D12_RESOURCE_STATE_RENDER_TARGET);
		const float black[4] = { 0.0f, 0.0f, 0.0f, 0.0f };
		CommandList->ClearRenderTargetView(RTV_Handle(texture->Get_RTV_Slot()), black, 0, nullptr);
	}
	else if (texture->Is_Depth_Target())
	{
		Ensure_State(texture, D3D12_RESOURCE_STATE_DEPTH_WRITE);
		CommandList->ClearDepthStencilView(DSV_Handle(texture->Get_DSV_Slot()), D3D12_CLEAR_FLAG_DEPTH | D3D12_CLEAR_FLAG_STENCIL, 1.0f, 0, 0, nullptr);
	}
	texture->Set_Initialized();
}

// Binds the selected targets to the command list being recorded.
void Bind_Targets()
{
	TargetHasDepth = false;
	if (!Recording || !FrameHasRenderTarget)
	{
		return;
	}

	if (TargetColor)
	{
		Initialize_Target(TargetColor);
		Ensure_State(TargetColor, D3D12_RESOURCE_STATE_RENDER_TARGET);
	}
	D3D12_CPU_DESCRIPTOR_HANDLE rtv = Current_RTV();

	D3D12_CPU_DESCRIPTOR_HANDLE dsv;
	DX12TextureClass * depth_texture = nullptr;
	TargetHasDepth = Current_DSV(dsv, &depth_texture);
	if (depth_texture)
	{
		Initialize_Target(depth_texture);
		Ensure_State(depth_texture, D3D12_RESOURCE_STATE_DEPTH_WRITE);
	}

	CommandList->OMSetRenderTargets(1, &rtv, FALSE, TargetHasDepth ? &dsv : nullptr);
}

// Moves the bound target textures back to their target states, in case an upload changed them.
void Ensure_Target_States()
{
	if (TargetColor)
	{
		Ensure_State(TargetColor, D3D12_RESOURCE_STATE_RENDER_TARGET);
	}
	if (TargetDepth && TargetHasDepth)
	{
		Ensure_State(TargetDepth, D3D12_RESOURCE_STATE_DEPTH_WRITE);
	}
}

void Apply_Viewport()
{
	if (!Recording)
	{
		return;
	}

	D3D12_VIEWPORT viewport = CurrentViewport;
	if (viewport.Width < 1.0f)
		viewport.Width = 1.0f;
	if (viewport.Height < 1.0f)
		viewport.Height = 1.0f;

	CommandList->RSSetViewports(1, &viewport);
	CommandList->RSSetScissorRects(1, &CurrentScissor);
}

// The whole current color target.
void Set_Full_Viewport()
{
	unsigned width = Target_Width();
	unsigned height = Target_Height();

	CurrentViewport.TopLeftX = 0.0f;
	CurrentViewport.TopLeftY = 0.0f;
	CurrentViewport.Width = (float)width;
	CurrentViewport.Height = (float)height;
	CurrentViewport.MinDepth = 0.0f;
	CurrentViewport.MaxDepth = 1.0f;

	CurrentScissor.left = 0;
	CurrentScissor.top = 0;
	CurrentScissor.right = (LONG)width;
	CurrentScissor.bottom = (LONG)height;

	Apply_Viewport();
}

// Sets the state every new command list starts with: descriptor heaps, root signature, targets and
// viewport. Recording only.
void Restore_Command_List_State()
{
	BoundPipelineState = nullptr;
	BoundTopology = D3D_PRIMITIVE_TOPOLOGY_UNDEFINED;
	BoundStencilRef = NO_STENCIL_REF;
	LastVSConstantsGPU = 0;
	LastPSConstantsGPU = 0;
	LastGameVSConstantsGPU = 0;
	LastGamePSConstantsGPU = 0;

	// A reset command list has no bindings, and setting the root signature leaves every root argument
	// undefined.
	Invalidate_Draw_Bindings();
	ID3D12DescriptorHeap * heaps[] = { SRVHeap.Get(), SamplerHeap.Get() };
	CommandList->SetDescriptorHeaps(2, heaps);
	CommandList->SetGraphicsRootSignature(RootSignature.Get());

	Bind_Targets();
	if (CurrentViewport.Width < 1.0f || CurrentViewport.Height < 1.0f)
	{
		Set_Full_Viewport();
	}
	else
	{
		Apply_Viewport();
	}
}

// Executes what the frame recorded so far, waits for the GPU and continues the frame in a new
// command list. The back buffer stays in the render target state. Recording only.
bool Flush_Frame_And_Wait()
{
	Record_Uploads(CommandList.Get());
	Trail_End_List();
	HRESULT hr = CommandList->Close();
	if (SUCCEEDED(hr))
	{
		ID3D12CommandList * lists[] = { CommandList.Get() };
		Queue->ExecuteCommandLists(1, lists);
		TrailSubmitted = TrailNumber;
	}
	else
	{
		Log_Failure("CommandList::Close (flush)", hr);
	}
	Wait_For_Fence(Signal_Queue(), DX12_WAIT_FLUSH);
	Process_Deferred();

	// The GPU is idle, so the frame's allocator can be reset; the frame memory stays in use.
	FrameSlot & frame = Frames[FrameIndex];
	HRESULT reset = frame.Allocator->Reset();
	if (SUCCEEDED(reset))
	{
		reset = CommandList->Reset(frame.Allocator.Get(), nullptr);
	}
	if (FAILED(reset))
	{
		// The frame cannot continue; end it as Submit_Frame would, so that the next Begin_Frame finds
		// the back buffer in the present state and starts on the next frame slot.
		Log_Failure("CommandList::Reset (flush)", reset);
		if (SUCCEEDED(hr) && FrameHasRenderTarget && SUCCEEDED(UploadAllocator->Reset())
			&& SUCCEEDED(UploadList->Reset(UploadAllocator.Get(), nullptr)))
		{
			Transition(UploadList.Get(), BackBuffers[BackBufferIndex].Get(), D3D12_RESOURCE_STATE_RENDER_TARGET, D3D12_RESOURCE_STATE_PRESENT);
			if (SUCCEEDED(UploadList->Close()))
			{
				ID3D12CommandList * lists[] = { UploadList.Get() };
				Queue->ExecuteCommandLists(1, lists);
			}
		}
		Recording = false;
		FrameHasRenderTarget = false;
		FrameEndsWithoutPresent = 0;
		// The upload list is only reset once the GPU is done with it.
		UINT64 fence = Signal_Queue();
		Frames[FrameIndex].FenceValue = fence;
		FrameIndex = (FrameIndex + 1) % FRAME_COUNT;
		FrameSlotPrepared = false;
		DX12Device::Invalidate_Frame_Memory();
		Wait_For_Fence(fence, DX12_WAIT_FLUSH);
		Process_Deferred();
		return false;
	}
	Restore_Command_List_State();
	return SUCCEEDED(hr);
}

void Release_Targets()
{
	if (TargetColor)
	{
		TargetColor->Release_Ref();
		TargetColor = nullptr;
	}
	if (TargetDepth)
	{
		TargetDepth->Release_Ref();
		TargetDepth = nullptr;
	}
	TargetDefaultDepth = true;
	TargetHasDepth = false;
}

// Writes source to dx12debug.log with line numbers, matching the compiler's error positions.
void Debug_Log_Source(const std::string & source)
{
	unsigned line = 1;
	size_t start = 0;
	while (start < source.size())
	{
		size_t end = source.find('\n', start);
		if (end == std::string::npos)
			end = source.size();
		Debug_Log("%4u: %s", line++, source.substr(start, end - start).c_str());
		start = end + 1;
	}
}


// Shader cache ---------------------------------------------------------------------------------------
//
// One file per compiled shader in <user data>\ShaderCache\, named by the 128-bit key in hex. The key
// covers everything that reaches D3DCompile: the source text, source name, entry point, target and flags
// (no defines or include handler are used), plus the cache format version. The compiled shader belongs
// to no graphics card, driver or version of d3dcompiler_47.dll. A file is only used when every header field and the bytecode checksum match; otherwise the
// shader is compiled and the file overwritten. Files are written to a unique temporary name and then
// renamed over the final name, so concurrent writers (other threads or processes) never expose a
// partial file. I/O errors are ignored: the compiled shader is used either way. Failed compiles are not
// stored.
//
// TheSuperHackers @performance DarBaala 29/12/2026 Shaders.dat beside the program holds the same entries for the
// shaders of the usual matches, so that a new player has no hitches when an effect is seen for the first time.
// Every entry is checked in the same way; without the file, or with a broken or old one, shaders are compiled as before.

const unsigned SHADER_CACHE_FORMAT_VERSION = 2;
const char SHADER_CACHE_MAGIC[8] = { 'D', 'X', '1', '2', 'S', 'H', 'C', '\0' };
const unsigned SHADER_CACHE_MAX_BYTECODE = 16 * 1024 * 1024;

struct ShaderCacheHeader
{
	char Magic[8];
	UINT32 FormatVersion;
	UINT32 HeaderSize;
	UINT64 Key[2];
	UINT32 SourceLength;
	UINT32 BytecodeSize;
	UINT64 BytecodeChecksum;
};

struct ShaderCacheKey
{
	UINT64 Lane[2];
};

char UserDataDirectory[MAX_PATH] = "";
std::mutex ShaderCacheMutex;			// guards the totals and the temporary file counter
unsigned ShaderCacheTempCounter = 0;
UINT64 ShaderCacheHitsTotal = 0;
UINT64 ShaderCacheStoresTotal = 0;
UINT64 ShaderCacheMissesTotal = 0;
UINT64 ShaderCacheBytesRead = 0;
UINT64 ShaderCacheBytesWritten = 0;

// Two independent 64-bit lanes: FNV-1a, and a multiply-xorshift mix with other constants.
void Hash_Bytes(ShaderCacheKey & key, const void * data, size_t size)
{
	const unsigned char * bytes = (const unsigned char *)data;
	UINT64 a = key.Lane[0];
	UINT64 b = key.Lane[1];
	for (size_t i = 0; i < size; ++i)
	{
		a = (a ^ bytes[i]) * 0x100000001b3ull;
		b = (b ^ bytes[i]) * 0x9e3779b97f4a7c15ull;
		b ^= b >> 29;
	}
	key.Lane[0] = a;
	key.Lane[1] = b;
}

// Each field is hashed with its length first, so field boundaries cannot shift.
void Hash_Field(ShaderCacheKey & key, const void * data, size_t size)
{
	const UINT64 length = size;
	Hash_Bytes(key, &length, sizeof(length));
	Hash_Bytes(key, data, size);
}

ShaderCacheKey Compute_Shader_Cache_Key(const std::string & source, const char * name, const char * entry, const char * target, UINT flags)
{
	ShaderCacheKey key;
	key.Lane[0] = 0xcbf29ce484222325ull;
	key.Lane[1] = 0x6a09e667f3bcc909ull;
	const UINT32 version = SHADER_CACHE_FORMAT_VERSION;
	Hash_Field(key, &version, sizeof(version));
	Hash_Field(key, source.data(), source.size());
	Hash_Field(key, name ? name : "", name ? strlen(name) : 0);
	Hash_Field(key, entry, strlen(entry));
	Hash_Field(key, target, strlen(target));
	Hash_Field(key, &flags, sizeof(flags));
	return key;
}

UINT64 Bytecode_Checksum(const void * data, size_t size)
{
	ShaderCacheKey sum;
	sum.Lane[0] = 0xcbf29ce484222325ull;
	sum.Lane[1] = 0;
	Hash_Bytes(sum, data, size);
	return sum.Lane[0];
}

bool Shader_Cache_Enabled()
{
	return !DX12Device_NoShaderCache && UserDataDirectory[0] != '\0' && D3DCreateBlobFunc != nullptr;
}

void Shader_Cache_Path(char * path, size_t size, const ShaderCacheKey & key, const char * suffix)
{
	snprintf(path, size, "%sShaderCache\\%016llx%016llx%s", UserDataDirectory,
		(unsigned long long)key.Lane[0], (unsigned long long)key.Lane[1], suffix);
}

// Everything of an entry except its bytecode.
bool Is_Shader_Cache_Header(const ShaderCacheHeader & header)
{
	return memcmp(header.Magic, SHADER_CACHE_MAGIC, sizeof(header.Magic)) == 0
		&& header.FormatVersion == SHADER_CACHE_FORMAT_VERSION
		&& header.HeaderSize == sizeof(header)
		&& header.BytecodeSize != 0 && header.BytecodeSize <= SHADER_CACHE_MAX_BYTECODE;
}

// Shaders.dat: this header, then the entries one after the other, each like a file of the cache.
const char SHADER_PACK_MAGIC[8] = { 'D', 'X', '1', '2', 'P', 'A', 'C', 'K' };
const LONGLONG SHADER_PACK_MAX_SIZE = 64 * 1024 * 1024;

struct ShaderPackHeader
{
	char Magic[8];
	UINT32 FormatVersion;
	UINT32 Count;
};

std::once_flag ShaderPackOnce;
std::vector<unsigned char> ShaderPack;		// both are only read after ShaderPackOnce
std::map<std::pair<UINT64, UINT64>, size_t> ShaderPackEntries;
std::atomic<unsigned> ShaderPackHits(0);

void Read_Shader_Pack()
{
	char path[MAX_PATH];
	const DWORD length = GetModuleFileNameA(nullptr, path, sizeof(path));
	char * name = length != 0 && length < sizeof(path) ? strrchr(path, '\\') : nullptr;
	if (name == nullptr || (size_t)(name + 1 - path) + sizeof("Shaders.dat") > sizeof(path))
	{
		return;
	}
	strcpy(name + 1, "Shaders.dat");
	HANDLE file = CreateFileA(path, GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_DELETE, nullptr, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr);
	if (file == INVALID_HANDLE_VALUE)
	{
		return;
	}
	LARGE_INTEGER file_size;
	DWORD read = 0;
	bool ok = false;
	if (GetFileSizeEx(file, &file_size) && file_size.QuadPart >= (LONGLONG)sizeof(ShaderPackHeader) && file_size.QuadPart <= SHADER_PACK_MAX_SIZE)
	{
		ShaderPack.resize((size_t)file_size.QuadPart);
		ok = ReadFile(file, ShaderPack.data(), (DWORD)ShaderPack.size(), &read, nullptr) && read == ShaderPack.size();
	}
	CloseHandle(file);

	ShaderPackHeader pack;
	if (ok)
	{
		memcpy(&pack, ShaderPack.data(), sizeof(pack));
		ok = memcmp(pack.Magic, SHADER_PACK_MAGIC, sizeof(pack.Magic)) == 0 && pack.FormatVersion == SHADER_CACHE_FORMAT_VERSION;
	}
	size_t at = sizeof(pack);
	for (UINT32 i = 0; ok && i < pack.Count; ++i)
	{
		ShaderCacheHeader header;
		if (ShaderPack.size() - at < sizeof(header))
		{
			break;
		}
		memcpy(&header, &ShaderPack[at], sizeof(header));
		if (!Is_Shader_Cache_Header(header) || ShaderPack.size() - at - sizeof(header) < header.BytecodeSize)
		{
			break;
		}
		ShaderPackEntries[std::make_pair(header.Key[0], header.Key[1])] = at;
		at += sizeof(header) + header.BytecodeSize;
	}
}

ComPtr<ID3DBlob> Load_Packed_Shader(const ShaderCacheKey & key, size_t source_length)
{
	std::call_once(ShaderPackOnce, Read_Shader_Pack);
	ComPtr<ID3DBlob> blob;
	const std::map<std::pair<UINT64, UINT64>, size_t>::const_iterator it = ShaderPackEntries.find(std::make_pair(key.Lane[0], key.Lane[1]));
	if (it == ShaderPackEntries.end())
	{
		return blob;
	}
	ShaderCacheHeader header;
	memcpy(&header, &ShaderPack[it->second], sizeof(header));
	const unsigned char * code = &ShaderPack[it->second + sizeof(header)];
	if (header.SourceLength != (UINT32)source_length || Bytecode_Checksum(code, header.BytecodeSize) != header.BytecodeChecksum
		|| FAILED(D3DCreateBlobFunc(header.BytecodeSize, &blob)))
	{
		blob.Reset();
		return blob;
	}
	memcpy(blob->GetBufferPointer(), code, header.BytecodeSize);
	++ShaderPackHits;
	return blob;
}

ComPtr<ID3DBlob> Load_Cached_Shader(const ShaderCacheKey & key, size_t source_length)
{
	char path[MAX_PATH];
	Shader_Cache_Path(path, sizeof(path), key, ".dxbc");
	HANDLE file = CreateFileA(path, GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_DELETE, nullptr, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr);
	if (file == INVALID_HANDLE_VALUE)
	{
		return nullptr;
	}

	ComPtr<ID3DBlob> blob;
	ShaderCacheHeader header;
	DWORD read = 0;
	LARGE_INTEGER file_size;
	if (GetFileSizeEx(file, &file_size)
		&& ReadFile(file, &header, sizeof(header), &read, nullptr) && read == sizeof(header)
		&& Is_Shader_Cache_Header(header)
		&& header.Key[0] == key.Lane[0] && header.Key[1] == key.Lane[1]
		&& header.SourceLength == (UINT32)source_length
		&& (UINT64)file_size.QuadPart == (UINT64)sizeof(header) + header.BytecodeSize
		&& SUCCEEDED(D3DCreateBlobFunc(header.BytecodeSize, &blob)))
	{
		if (!ReadFile(file, blob->GetBufferPointer(), header.BytecodeSize, &read, nullptr) || read != header.BytecodeSize
			|| Bytecode_Checksum(blob->GetBufferPointer(), header.BytecodeSize) != header.BytecodeChecksum)
		{
			blob.Reset();
		}
	}
	else
	{
		blob.Reset();
	}
	CloseHandle(file);

	if (blob)
	{
		std::lock_guard<std::mutex> lock(ShaderCacheMutex);
		++ShaderCacheHitsTotal;
		ShaderCacheBytesRead += sizeof(header) + header.BytecodeSize;
	}
	return blob;
}

void Store_Cached_Shader(const ShaderCacheKey & key, size_t source_length, ID3DBlob * code)
{
	const SIZE_T size = code->GetBufferSize();
	if (size == 0 || size > SHADER_CACHE_MAX_BYTECODE)
	{
		return;
	}

	ShaderCacheHeader header;
	memset(&header, 0, sizeof(header));
	memcpy(header.Magic, SHADER_CACHE_MAGIC, sizeof(header.Magic));
	header.FormatVersion = SHADER_CACHE_FORMAT_VERSION;
	header.HeaderSize = sizeof(header);
	header.Key[0] = key.Lane[0];
	header.Key[1] = key.Lane[1];
	header.SourceLength = (UINT32)source_length;
	header.BytecodeSize = (UINT32)size;
	header.BytecodeChecksum = Bytecode_Checksum(code->GetBufferPointer(), size);

	char directory[MAX_PATH];
	snprintf(directory, sizeof(directory), "%sShaderCache", UserDataDirectory);
	CreateDirectoryA(directory, nullptr);

	unsigned counter;
	{
		std::lock_guard<std::mutex> lock(ShaderCacheMutex);
		counter = ++ShaderCacheTempCounter;
	}
	char suffix[64];
	snprintf(suffix, sizeof(suffix), ".%lu.%lu.%u.tmp", (unsigned long)GetCurrentProcessId(), (unsigned long)GetCurrentThreadId(), counter);
	char temp_path[MAX_PATH];
	char final_path[MAX_PATH];
	Shader_Cache_Path(temp_path, sizeof(temp_path), key, suffix);
	Shader_Cache_Path(final_path, sizeof(final_path), key, ".dxbc");

	HANDLE file = CreateFileA(temp_path, GENERIC_WRITE, 0, nullptr, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
	if (file == INVALID_HANDLE_VALUE)
	{
		return;
	}
	DWORD written = 0;
	DWORD written_code = 0;
	const bool ok = WriteFile(file, &header, sizeof(header), &written, nullptr) && written == sizeof(header)
		&& WriteFile(file, code->GetBufferPointer(), (DWORD)size, &written_code, nullptr) && written_code == size;
	CloseHandle(file);

	if (ok && MoveFileExA(temp_path, final_path, MOVEFILE_REPLACE_EXISTING))
	{
		std::lock_guard<std::mutex> lock(ShaderCacheMutex);
		++ShaderCacheStoresTotal;
		ShaderCacheBytesWritten += sizeof(header) + size;
		++DX12Device_Counters.ShaderCacheStores;
	}
	else
	{
		DeleteFileA(temp_path);
	}
}

ComPtr<ID3DBlob> Compile_Shader(const std::string & source, const char * name, const char * entry, const char * target)
{
	UINT flags = D3DCOMPILE_ENABLE_STRICTNESS;
#ifdef _DEBUG
	flags |= D3DCOMPILE_DEBUG | D3DCOMPILE_SKIP_OPTIMIZATION;
#else
	flags |= D3DCOMPILE_OPTIMIZATION_LEVEL3;
#endif

	// A cached copy of exactly this compile, if there is one (see the shader cache above).
	const bool use_cache = Shader_Cache_Enabled();
	ShaderCacheKey cache_key;
	memset(&cache_key, 0, sizeof(cache_key));
	if (use_cache)
	{
		cache_key = Compute_Shader_Cache_Key(source, name, entry, target, flags);
		ComPtr<ID3DBlob> cached = Load_Packed_Shader(cache_key, source.size());
		if (!cached)
		{
			cached = Load_Cached_Shader(cache_key, source.size());
		}
		if (cached)
		{
			++DX12Device_Counters.ShaderCacheHits;
			return cached;
		}
		std::lock_guard<std::mutex> lock(ShaderCacheMutex);
		++ShaderCacheMissesTotal;
	}

	ComPtr<ID3DBlob> code;
	ComPtr<ID3DBlob> errors;
	const UINT64 compile_start = Query_Ticks();
	HRESULT hr = D3DCompileFunc(source.c_str(), source.size(), name, nullptr, nullptr, entry, target, flags, 0, &code, &errors);
	++DX12Device_Counters.ShaderCompiles;
	DX12Device_Counters.ShaderCompileTicks += Query_Ticks() - compile_start;
	if (FAILED(hr))
	{
		const char * output = errors ? (const char *)errors->GetBufferPointer() : "no compiler output";
		WWDEBUG_SAY(("DX12: compiling %s (%s) failed (0x%08x): %s", name, target, (unsigned)hr, output));
		Debug_Log("frame %llu: compiling %s (%s) failed (0x%08x):\n%s", DX12Device::Get_Frame_Number(), name, target, (unsigned)hr, output);
		Debug_Log_Source(source);
		Flush_Debug_Log_Now();
		return nullptr;
	}
	if (use_cache && code)
	{
		Store_Cached_Shader(cache_key, source.size(), code.Get());
	}
	return code;
}

const ShaderEntry & Get_Vertex_Shader(const DX12VSKey & key)
{
	VertexShaderMap::iterator it = VertexShaders.find(key);
	if (it != VertexShaders.end())
	{
		return it->second;
	}

	std::string source;
	DX12FFP_Generate_Vertex_Shader(key, source);

	char name[64];
	snprintf(name, sizeof(name), "ffp_vs_%08x", DX12FFP_Hash(&key, sizeof(key)));

	ShaderEntry entry;
	entry.Id = NextShaderId++;
	entry.Code = Compile_Shader(source, name, "VSMain", "vs_5_0");
	if (entry.Code)
	{
		Debug_Log("frame %llu: compiled %s (FVF 0x%x)", DX12Device::Get_Frame_Number(), name, key.FVF);
	}
	return VertexShaders.insert(VertexShaderMap::value_type(key, entry)).first->second;
}

const ShaderEntry & Get_Pixel_Shader(const DX12PSKey & key)
{
	PixelShaderMap::iterator it = PixelShaders.find(key);
	if (it != PixelShaders.end())
	{
		return it->second;
	}

	std::string source;
	DX12FFP_Generate_Pixel_Shader(key, source);

	char name[64];
	snprintf(name, sizeof(name), "ffp_ps_%08x", DX12FFP_Hash(&key, sizeof(key)));

	ShaderEntry entry;
	entry.Id = NextShaderId++;
	entry.Code = Compile_Shader(source, name, "PSMain", "ps_5_0");
	if (entry.Code)
	{
		Debug_Log("frame %llu: compiled %s", DX12Device::Get_Frame_Number(), name);
	}
	return PixelShaders.insert(PixelShaderMap::value_type(key, entry)).first->second;
}

// The compiled code of a registered game shader; variant is for pixel shaders. A failed compile is
// cached with null Code.
const ShaderEntry & Get_Game_Shader(int index, const DX12GamePSVariant * variant)
{
	static const ShaderEntry none;
	if (index < 0 || index >= (int)GameShaderCaches.size())
	{
		return none;
	}

	GameShaderCache & cache = GameShaderCaches[index];
	const bool vertex_shader = DX12GameShaders_Is_Vertex_Shader(index);
	DX12GamePSVariant key;
	memset(&key, 0, sizeof(key));
	ShaderEntry * entry;
	if (vertex_shader)
	{
		if (cache.VertexCompiled)
		{
			return cache.Vertex;
		}
		cache.VertexCompiled = true;
		entry = &cache.Vertex;
	}
	else
	{
		if (variant)
		{
			key = *variant;
		}
		std::map<DX12GamePSVariant, ShaderEntry, GamePSVariantLess>::iterator it = cache.Pixel.find(key);
		if (it != cache.Pixel.end())
		{
			return it->second;
		}
		entry = &cache.Pixel[key];
	}

	std::string source;
	const char * entry_point = "";
	const char * target = "";
	DX12GameShaders_Generate(index, vertex_shader ? nullptr : &key, source, &entry_point, &target);

	char name[128];
	if (vertex_shader)
		snprintf(name, sizeof(name), "game_%s", DX12GameShaders_Get_Name(index));
	else
		snprintf(name, sizeof(name), "game_%s_%08x", DX12GameShaders_Get_Name(index), DX12FFP_Hash(&key, sizeof(key)));

	entry->Id = NextShaderId++;
	entry->Code = Compile_Shader(source, name, entry_point, target);
	if (entry->Code)
	{
		Debug_Log("frame %llu: compiled %s", DX12Device::Get_Frame_Number(), name);
	}
	return *entry;
}

// Returns the id of the input layout for a game vertex shader declaration, adding it when new.
unsigned Intern_Game_Layout(const DX12GameInputLayout & source)
{
	for (size_t i = 0; i < GameLayouts.size(); ++i)
	{
		if (memcmp(&GameLayouts[i].Source, &source, sizeof(source)) == 0)
		{
			return (unsigned)i + 1;
		}
	}

	GameLayout layout;
	memset(&layout, 0, sizeof(layout));
	layout.Source = source;
	for (unsigned i = 0; i < source.ElementCount; ++i)
	{
		D3D12_INPUT_ELEMENT_DESC & element = layout.Layout.Elements[i];
		element.SemanticName = "V";
		element.SemanticIndex = source.Elements[i].Register;
		element.Format = (DXGI_FORMAT)source.Elements[i].Format;
		element.InputSlot = 0;
		element.AlignedByteOffset = source.Elements[i].Offset;
		element.InputSlotClass = D3D12_INPUT_CLASSIFICATION_PER_VERTEX_DATA;
		element.InstanceDataStepRate = 0;
	}
	layout.Layout.ElementCount = source.ElementCount;
	layout.Layout.Size = source.Size;
	GameLayouts.push_back(layout);
	return (unsigned)GameLayouts.size();
}

// Builds the input layout for a Direct3D 8 FVF. Fails for formats without a position or with
// more texture coordinate sets than Direct3D 8 allows.
bool Decode_FVF(unsigned fvf, FVFLayout & layout)
{
	static const DXGI_FORMAT texcoord_formats[4] =
	{
		DXGI_FORMAT_R32G32_FLOAT,			// D3DFVF_TEXTUREFORMAT2
		DXGI_FORMAT_R32G32B32_FLOAT,		// D3DFVF_TEXTUREFORMAT3
		DXGI_FORMAT_R32G32B32A32_FLOAT,		// D3DFVF_TEXTUREFORMAT4
		DXGI_FORMAT_R32_FLOAT,				// D3DFVF_TEXTUREFORMAT1
	};
	static const unsigned texcoord_sizes[4] = { 8, 12, 16, 4 };

	memset(&layout, 0, sizeof(layout));

	unsigned offset = 0;
	unsigned count = 0;

	D3D12_INPUT_ELEMENT_DESC element;
	memset(&element, 0, sizeof(element));
	element.InputSlot = 0;
	element.InputSlotClass = D3D12_INPUT_CLASSIFICATION_PER_VERTEX_DATA;
	element.InstanceDataStepRate = 0;

	unsigned position = fvf & FVF_POSITION_MASK;
	element.SemanticName = "POSITION";
	element.SemanticIndex = 0;
	element.AlignedByteOffset = 0;
	if (position == FVF_XYZ)
	{
		element.Format = DXGI_FORMAT_R32G32B32_FLOAT;
		offset = 12;
	}
	else if (position == FVF_XYZRHW)
	{
		element.Format = DXGI_FORMAT_R32G32B32A32_FLOAT;
		offset = 16;
	}
	else if (position >= FVF_XYZB1)
	{
		// Blend weights are skipped; there is no vertex blending in milestone 1.
		element.Format = DXGI_FORMAT_R32G32B32_FLOAT;
		offset = 12 + 4 * (((position - FVF_XYZB1) >> 1) + 1);
	}
	else
	{
		return false;
	}
	layout.Elements[count++] = element;

	bool normal = (fvf & FVF_NORMAL) != 0;
	if (normal)
	{
		element.SemanticName = "NORMAL";
		element.SemanticIndex = 0;
		element.Format = DXGI_FORMAT_R32G32B32_FLOAT;
		element.AlignedByteOffset = offset;
		layout.Elements[count++] = element;
		offset += 12;
	}

	if (fvf & FVF_PSIZE)
	{
		offset += 4;
	}

	// Direct3D 8 colors are BGRA bytes; the vertex shader swizzles them back.
	bool diffuse = (fvf & FVF_DIFFUSE) != 0;
	if (diffuse)
	{
		element.SemanticName = "COLOR";
		element.SemanticIndex = 0;
		element.Format = DXGI_FORMAT_R8G8B8A8_UNORM;
		element.AlignedByteOffset = offset;
		layout.Elements[count++] = element;
		offset += 4;
	}

	bool specular = (fvf & FVF_SPECULAR) != 0;
	if (specular)
	{
		element.SemanticName = "COLOR";
		element.SemanticIndex = 1;
		element.Format = DXGI_FORMAT_R8G8B8A8_UNORM;
		element.AlignedByteOffset = offset;
		layout.Elements[count++] = element;
		offset += 4;
	}

	unsigned texcount = (fvf & FVF_TEXCOUNT_MASK) >> FVF_TEXCOUNT_SHIFT;
	if (texcount > FVF_MAX_TEXCOORDS)
	{
		return false;
	}
	for (unsigned i = 0; i < texcount; ++i)
	{
		unsigned size_bits = (fvf >> (16 + i * 2)) & 3;
		element.SemanticName = "TEXCOORD";
		element.SemanticIndex = i;
		element.Format = texcoord_formats[size_bits];
		element.AlignedByteOffset = offset;
		layout.Elements[count++] = element;
		offset += texcoord_sizes[size_bits];
	}

	layout.ElementCount = count;
	layout.Size = offset;
	return true;
}

D3D12_BLEND Map_Blend(unsigned blend, bool alpha, D3D12_BLEND fallback)
{
	if (blend < 1 || blend > 11)
	{
		return fallback;
	}

	// Direct3D 12 does not accept color factors for the alpha channel.
	if (alpha)
	{
		switch (blend)
		{
		case D3D12_BLEND_SRC_COLOR: return D3D12_BLEND_SRC_ALPHA;
		case D3D12_BLEND_INV_SRC_COLOR: return D3D12_BLEND_INV_SRC_ALPHA;
		case D3D12_BLEND_DEST_COLOR: return D3D12_BLEND_DEST_ALPHA;
		case D3D12_BLEND_INV_DEST_COLOR: return D3D12_BLEND_INV_DEST_ALPHA;
		default: break;
		}
	}
	return (D3D12_BLEND)blend;
}

ID3D12PipelineState * Get_Pipeline_State(const PSOKey & key, const FVFLayout & layout, ID3DBlob * vertex_shader, ID3DBlob * pixel_shader)
{
	std::map<PSOKey, ComPtr<ID3D12PipelineState>, PSOKeyLess>::iterator it = PipelineStates.find(key);
	if (it != PipelineStates.end())
	{
		return it->second.Get();
	}

	ComPtr<ID3D12PipelineState> pso;
	if (vertex_shader && pixel_shader)
	{
		D3D12_GRAPHICS_PIPELINE_STATE_DESC desc;
		memset(&desc, 0, sizeof(desc));
		desc.pRootSignature = RootSignature.Get();
		desc.VS.pShaderBytecode = vertex_shader->GetBufferPointer();
		desc.VS.BytecodeLength = vertex_shader->GetBufferSize();
		desc.PS.pShaderBytecode = pixel_shader->GetBufferPointer();
		desc.PS.BytecodeLength = pixel_shader->GetBufferSize();

		D3D12_BLEND src_color, dest_color, src_alpha, dest_alpha;
		if (key.SrcBlend == BLEND_BOTHSRCALPHA)
		{
			src_color = src_alpha = D3D12_BLEND_SRC_ALPHA;
			dest_color = dest_alpha = D3D12_BLEND_INV_SRC_ALPHA;
		}
		else if (key.SrcBlend == BLEND_BOTHINVSRCALPHA)
		{
			src_color = src_alpha = D3D12_BLEND_INV_SRC_ALPHA;
			dest_color = dest_alpha = D3D12_BLEND_SRC_ALPHA;
		}
		else
		{
			src_color = Map_Blend(key.SrcBlend, false, D3D12_BLEND_ONE);
			src_alpha = Map_Blend(key.SrcBlend, true, D3D12_BLEND_ONE);
			dest_color = Map_Blend(key.DestBlend, false, D3D12_BLEND_ZERO);
			dest_alpha = Map_Blend(key.DestBlend, true, D3D12_BLEND_ZERO);
		}
		D3D12_BLEND_OP blend_op = (key.BlendOp >= 1 && key.BlendOp <= 5) ? (D3D12_BLEND_OP)key.BlendOp : D3D12_BLEND_OP_ADD;

		D3D12_RENDER_TARGET_BLEND_DESC & blend = desc.BlendState.RenderTarget[0];
		blend.BlendEnable = key.AlphaBlendEnable ? TRUE : FALSE;
		blend.LogicOpEnable = FALSE;
		blend.SrcBlend = src_color;
		blend.DestBlend = dest_color;
		blend.BlendOp = blend_op;
		blend.SrcBlendAlpha = src_alpha;
		blend.DestBlendAlpha = dest_alpha;
		blend.BlendOpAlpha = blend_op;
		blend.LogicOp = D3D12_LOGIC_OP_NOOP;
		blend.RenderTargetWriteMask = (UINT8)(key.ColorWriteMask & D3D12_COLOR_WRITE_ENABLE_ALL);
		desc.SampleMask = 0xffffffff;

		D3D12_RASTERIZER_DESC & raster = desc.RasterizerState;
		raster.FillMode = (key.FillMode == 2) ? D3D12_FILL_MODE_WIREFRAME : D3D12_FILL_MODE_SOLID;
		if (key.CullMode == 2)
			raster.CullMode = D3D12_CULL_MODE_FRONT;
		else if (key.CullMode == 3)
			raster.CullMode = D3D12_CULL_MODE_BACK;
		else
			raster.CullMode = D3D12_CULL_MODE_NONE;
		raster.FrontCounterClockwise = FALSE;
		raster.DepthBias = key.DepthBias * ZBIAS_TO_DEPTH_BIAS;
		raster.DepthBiasClamp = 0.0f;
		raster.SlopeScaledDepthBias = 0.0f;
		raster.DepthClipEnable = TRUE;
		raster.MultisampleEnable = FALSE;
		raster.AntialiasedLineEnable = FALSE;
		raster.ForcedSampleCount = 0;
		raster.ConservativeRaster = D3D12_CONSERVATIVE_RASTERIZATION_MODE_OFF;

		D3D12_DEPTH_STENCIL_DESC & depth = desc.DepthStencilState;
		depth.DepthEnable = key.ZEnable ? TRUE : FALSE;
		depth.DepthWriteMask = key.ZWriteEnable ? D3D12_DEPTH_WRITE_MASK_ALL : D3D12_DEPTH_WRITE_MASK_ZERO;
		depth.DepthFunc = (key.ZFunc >= 1 && key.ZFunc <= 8) ? (D3D12_COMPARISON_FUNC)key.ZFunc : D3D12_COMPARISON_FUNC_LESS_EQUAL;
		D3D12_DEPTH_STENCILOP_DESC stencil_op = { D3D12_STENCIL_OP_KEEP, D3D12_STENCIL_OP_KEEP, D3D12_STENCIL_OP_KEEP, D3D12_COMPARISON_FUNC_ALWAYS };
		if (key.StencilEnable)
		{
			// Direct3D 8 has no two-sided stencil, so both faces use the same operations.
			depth.StencilEnable = TRUE;
			depth.StencilReadMask = (UINT8)key.StencilReadMask;
			depth.StencilWriteMask = (UINT8)key.StencilWriteMask;
			stencil_op.StencilFailOp = (D3D12_STENCIL_OP)key.StencilFail;
			stencil_op.StencilDepthFailOp = (D3D12_STENCIL_OP)key.StencilZFail;
			stencil_op.StencilPassOp = (D3D12_STENCIL_OP)key.StencilPass;
			stencil_op.StencilFunc = (D3D12_COMPARISON_FUNC)key.StencilFunc;
		}
		else
		{
			depth.StencilEnable = FALSE;
			depth.StencilReadMask = D3D12_DEFAULT_STENCIL_READ_MASK;
			depth.StencilWriteMask = D3D12_DEFAULT_STENCIL_WRITE_MASK;
		}
		depth.FrontFace = stencil_op;
		depth.BackFace = stencil_op;

		desc.InputLayout.pInputElementDescs = layout.Elements;
		desc.InputLayout.NumElements = layout.ElementCount;
		desc.IBStripCutValue = D3D12_INDEX_BUFFER_STRIP_CUT_VALUE_DISABLED;
		desc.PrimitiveTopologyType = (D3D12_PRIMITIVE_TOPOLOGY_TYPE)key.TopologyType;
		desc.NumRenderTargets = 1;
		desc.RTVFormats[0] = (DXGI_FORMAT)key.RTVFormat;
		desc.DSVFormat = (DXGI_FORMAT)key.DSVFormat;
		desc.SampleDesc.Count = 1;
		desc.SampleDesc.Quality = 0;

		const UINT64 create_start = Query_Ticks();
		HRESULT hr = D3D->CreateGraphicsPipelineState(&desc, IID_PPV_ARGS(&pso));
		++DX12Device_Counters.PipelineCreates;
		DX12Device_Counters.PipelineCreateTicks += Query_Ticks() - create_start;
		if (FAILED(hr))
		{
			WWDEBUG_SAY(("DX12: CreateGraphicsPipelineState failed (0x%08x) for FVF 0x%x", (unsigned)hr, key.FVF));
			Debug_Log("frame %llu: CreateGraphicsPipelineState failed (0x%08x) for FVF 0x%x, input layout %u, shaders %u/%u",
				DX12Device::Get_Frame_Number(), (unsigned)hr, key.FVF, key.InputLayout, key.VertexShader, key.PixelShader);
			Flush_Debug_Log_Now();
			pso.Reset();
		}
	}

	// A failed pipeline state is cached too, so it is reported only once.
	PipelineStates[key] = pso;
	return pso.Get();
}

D3D12_GPU_DESCRIPTOR_HANDLE SRV_GPU_Handle(unsigned slot)
{
	D3D12_GPU_DESCRIPTOR_HANDLE handle = SRVHeapGPU;
	handle.ptr += (UINT64)slot * SRVDescriptorSize;
	return handle;
}

D3D12_CPU_DESCRIPTOR_HANDLE SRV_CPU_Handle(unsigned slot)
{
	D3D12_CPU_DESCRIPTOR_HANDLE handle = SRVHeapCPU;
	handle.ptr += (SIZE_T)slot * SRVDescriptorSize;
	return handle;
}

// Returns the descriptor table for a texture, writing its view into its slot on first use and
// adding a transition to PIXEL_SHADER_RESOURCE when needed. Null textures bind the white texture,
// and so do the textures bound as the current targets, which cannot be read while they are written.
D3D12_GPU_DESCRIPTOR_HANDLE Bind_Texture(DX12TextureClass * texture, D3D12_RESOURCE_BARRIER * barriers, unsigned & barrier_count)
{
	if (texture && !texture->Is_CPU_Only() && texture != TargetColor && !(texture == TargetDepth && TargetHasDepth))
	{
		ID3D12Resource * resource = texture->Peek_Resource();
		unsigned slot = texture->Get_SRV_Slot();
		if (resource && slot > 0 && slot < SRV_HEAP_SIZE)
		{
			if (SRVSlotResources[slot] != resource)
			{
				DX12Device_Write_SRV(slot, resource, texture->Get_DXGI_Format(), texture->Get_Level_Count(), texture->Get_SRV_Component_Mapping());
				++DX12Device_Counters.SRVWrites;
				SRVSlotResources[slot] = resource;
			}
			// Recorded before the batched transitions, while the target is still in its initial state.
			Initialize_Target(texture);
			if (texture->Get_State() != (unsigned)D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE)
			{
				barriers[barrier_count++] = Make_Transition(resource, (D3D12_RESOURCE_STATES)texture->Get_State(), D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE);
				texture->Set_State(D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE);
			}
			return SRV_GPU_Handle(slot);
		}
	}
	return SRV_GPU_Handle(0);
}

// D3DTEXTUREFILTERTYPE: 0 none, 1 point, 2 linear, 3 anisotropic, 4/5 cubic (treated as linear).
// D3DTEXTUREADDRESS equals D3D12_TEXTURE_ADDRESS_MODE (1 wrap .. 5 mirror once).
// min_lod is the texture's SetLOD level: the most detailed mip level that is sampled. Without a mip
// filter Direct3D 8 samples that level only, so it becomes the single level here.
D3D12_GPU_DESCRIPTOR_HANDLE Get_Sampler(unsigned min_filter, unsigned mag_filter, unsigned mip_filter, unsigned address_u, unsigned address_v, unsigned max_anisotropy, unsigned min_lod)
{
	if (min_lod > 15)
		min_lod = 15;
	if (min_filter > 3)
		min_filter = 2;
	if (mag_filter > 3)
		mag_filter = 2;
	if (mip_filter > 3)
		mip_filter = 2;
	if (address_u < 1 || address_u > 5)
		address_u = 1;
	if (address_v < 1 || address_v > 5)
		address_v = 1;

	bool anisotropic = (min_filter == 3 || mag_filter == 3);
	if (!anisotropic || max_anisotropy < 1)
		max_anisotropy = 1;
	if (max_anisotropy > 16)
		max_anisotropy = 16;

	unsigned key = min_filter | (mag_filter << 2) | (mip_filter << 4) | (address_u << 6) | (address_v << 9) | ((max_anisotropy - 1) << 12) | (min_lod << 16);

	unsigned index = 0;
	std::map<unsigned, unsigned>::iterator it = SamplerCache.find(key);
	if (it != SamplerCache.end())
	{
		index = it->second;
	}
	else if (SamplerCache.size() >= SAMPLER_HEAP_SIZE)
	{
		if (!LoggedSamplerHeapFull)
		{
			WWDEBUG_SAY(("DX12: sampler heap is full"));
			LoggedSamplerHeapFull = true;
		}
	}
	else
	{
		index = (unsigned)SamplerCache.size();
		SamplerCache[key] = index;

		D3D12_SAMPLER_DESC desc;
		memset(&desc, 0, sizeof(desc));
		if (anisotropic)
		{
			desc.Filter = D3D12_FILTER_ANISOTROPIC;
		}
		else
		{
			D3D12_FILTER_TYPE min_type = (min_filter == 2) ? D3D12_FILTER_TYPE_LINEAR : D3D12_FILTER_TYPE_POINT;
			D3D12_FILTER_TYPE mag_type = (mag_filter == 2) ? D3D12_FILTER_TYPE_LINEAR : D3D12_FILTER_TYPE_POINT;
			D3D12_FILTER_TYPE mip_type = (mip_filter >= 2) ? D3D12_FILTER_TYPE_LINEAR : D3D12_FILTER_TYPE_POINT;
			desc.Filter = D3D12_ENCODE_BASIC_FILTER(min_type, mag_type, mip_type, D3D12_FILTER_REDUCTION_TYPE_STANDARD);
		}
		desc.AddressU = (D3D12_TEXTURE_ADDRESS_MODE)address_u;
		desc.AddressV = (D3D12_TEXTURE_ADDRESS_MODE)address_v;
		desc.AddressW = D3D12_TEXTURE_ADDRESS_MODE_WRAP;
		desc.MipLODBias = 0.0f;
		desc.MaxAnisotropy = max_anisotropy;
		desc.ComparisonFunc = D3D12_COMPARISON_FUNC_NEVER;
		desc.MinLOD = (float)min_lod;
		desc.MaxLOD = (mip_filter == 0) ? (float)min_lod : D3D12_FLOAT32_MAX;

		D3D12_CPU_DESCRIPTOR_HANDLE cpu = SamplerHeapCPU;
		cpu.ptr += (SIZE_T)index * SamplerDescriptorSize;
		D3D->CreateSampler(&desc, cpu);
		++DX12Device_Counters.SamplerCreates;
	}

	D3D12_GPU_DESCRIPTOR_HANDLE gpu = SamplerHeapGPU;
	gpu.ptr += (UINT64)index * SamplerDescriptorSize;
	return gpu;
}

// Get_Sampler for a texture stage of Draw, through the per-stage cache.
D3D12_GPU_DESCRIPTOR_HANDLE Get_Stage_Sampler(unsigned stage, unsigned min_filter, unsigned mag_filter, unsigned mip_filter, unsigned address_u, unsigned address_v, unsigned max_anisotropy, unsigned min_lod)
{
	StageSampler & cache = StageSamplers[stage];
	if (cache.Valid && cache.Args[0] == min_filter && cache.Args[1] == mag_filter && cache.Args[2] == mip_filter
		&& cache.Args[3] == address_u && cache.Args[4] == address_v && cache.Args[5] == max_anisotropy && cache.Args[6] == min_lod)
	{
		return cache.Handle;
	}
	cache.Handle = Get_Sampler(min_filter, mag_filter, mip_filter, address_u, address_v, max_anisotropy, min_lod);
	cache.Args[0] = min_filter;
	cache.Args[1] = mag_filter;
	cache.Args[2] = mip_filter;
	cache.Args[3] = address_u;
	cache.Args[4] = address_v;
	cache.Args[5] = max_anisotropy;
	cache.Args[6] = min_lod;
	cache.Valid = true;
	return cache.Handle;
}

void Color_To_Float4(unsigned argb, float * out)
{
	out[0] = ((argb >> 16) & 0xff) / 255.0f;
	out[1] = ((argb >> 8) & 0xff) / 255.0f;
	out[2] = (argb & 0xff) / 255.0f;
	out[3] = ((argb >> 24) & 0xff) / 255.0f;
}

// Copies constants into frame memory, reusing the previous copy when nothing changed.
UINT64 Upload_Constants(const void * data, unsigned size, void * last, UINT64 & last_gpu)
{
	if (last_gpu != 0 && memcmp(data, last, size) == 0)
	{
		++DX12Device_Counters.ConstantReuses;
		return last_gpu;
	}
	++DX12Device_Counters.ConstantUploads;
	DX12Device_Counters.ConstantBytes += size;

	void * cpu = nullptr;
	unsigned long long gpu = 0;
	if (!DX12Device::Allocate_Frame_Memory(size, &cpu, &gpu))
	{
		return 0;
	}
	memcpy(cpu, data, size);
	memcpy(last, data, size);
	last_gpu = gpu;
	return gpu;
}

bool Select_Adapter()
{
	bool found = false;
	bool too_old = false;
	SIZE_T refused_memory = 0;
	HRESULT refused = S_OK;
	AdapterName[0] = '\0';
	ListedAdapters.clear();
	ComPtr<IDXGIAdapter1> candidate;
	// The test sees the first card twice and refuses one of the two.
	for (UINT i = 0; TestRefuseAdapter >= 0 ? i < 2 && Factory->EnumAdapters1(0, &candidate) == S_OK
			: Factory->EnumAdapters1(i, &candidate) != DXGI_ERROR_NOT_FOUND; ++i)
	{
		DXGI_ADAPTER_DESC1 desc;
		if (FAILED(candidate->GetDesc1(&desc)))
		{
			continue;
		}
		DX12Device::ListedAdapter listed = {};
		WideCharToMultiByte(CP_UTF8, 0, desc.Description, -1, listed.Name, sizeof(listed.Name) - 1, nullptr, nullptr);
		listed.Vendor = desc.VendorId;
		listed.Device = desc.DeviceId;
		listed.Megabytes = (unsigned)(desc.DedicatedVideoMemory >> 20);
		listed.Flags = desc.Flags;
		if (desc.Flags & DXGI_ADAPTER_FLAG_SOFTWARE)
		{
			listed.Software = true;	// not asked
			ListedAdapters.push_back(listed);
			continue;
		}
		HRESULT hr = D3D12CreateDeviceFunc(candidate.Get(), D3D_FEATURE_LEVEL_11_0, __uuidof(ID3D12Device), nullptr);
		if (TestRefuseAdapter == (int)i)
		{
			hr = DXGI_ERROR_UNSUPPORTED;
		}
		if (TestFailInit == DX12Device::FAILURE_CARD_TOO_OLD)
		{
			hr = DXGI_ERROR_UNSUPPORTED;
		}
		else if (TestFailInit == DX12Device::FAILURE_NO_DEVICE)
		{
			hr = DXGI_ERROR_DEVICE_REMOVED;
		}
		listed.Result = hr;
		ListedAdapters.push_back(listed);
		if (FAILED(hr))
		{
			// The message names the biggest of the refused cards.
			if (refused == S_OK || desc.DedicatedVideoMemory > refused_memory)
			{
				refused = hr;
				refused_memory = desc.DedicatedVideoMemory;
				if (!found)
				{
					AdapterDesc = desc;	// for Get_Adapter_Id
				}
				too_old = hr == DXGI_ERROR_UNSUPPORTED || hr == E_NOINTERFACE || hr == E_INVALIDARG;
				WideCharToMultiByte(CP_ACP, 0, desc.Description, -1, AdapterName, sizeof(AdapterName), nullptr, nullptr);
				AdapterName[sizeof(AdapterName) - 1] = '\0';
			}
			continue;
		}
		if (!found || desc.DedicatedVideoMemory > AdapterDesc.DedicatedVideoMemory)
		{
			Adapter = candidate;
			AdapterDesc = desc;
			found = true;
		}
	}

	if (found)
	{
		WideCharToMultiByte(CP_ACP, 0, AdapterDesc.Description, -1, AdapterName, sizeof(AdapterName), nullptr, nullptr);
		AdapterName[sizeof(AdapterName) - 1] = '\0';
	}
	else if (refused == S_OK)
	{
		Set_Failure_Reason("no graphics card with a driver was found");
	}
	else
	{
		LastFailureKind = too_old ? DX12Device::FAILURE_CARD_TOO_OLD : DX12Device::FAILURE_NO_DEVICE;
		Set_Failure_Reason("Direct3D 12 at feature level 11_0 was refused, 0x%08x", (unsigned)refused);
	}
	return found;
}

bool Display_Mode_Less(const DX12Device::DisplayMode & a, const DX12Device::DisplayMode & b)
{
	if (a.Width != b.Width)
		return a.Width < b.Width;
	return a.Height < b.Height;
}

bool Display_Mode_Equal(const DX12Device::DisplayMode & a, const DX12Device::DisplayMode & b)
{
	return a.Width == b.Width && a.Height == b.Height;
}

void Enumerate_Display_Modes()
{
	DisplayModes.clear();

	ComPtr<IDXGIOutput> output;
	if (FAILED(Adapter->EnumOutputs(0, &output)))
	{
		// On hybrid laptops the display can be attached to another adapter than the one we render with.
		output.Reset();
		ComPtr<IDXGIAdapter1> other;
		for (UINT i = 0; output.Get() == nullptr && Factory->EnumAdapters1(i, &other) != DXGI_ERROR_NOT_FOUND; ++i)
		{
			if (FAILED(other->EnumOutputs(0, &output)))
			{
				output.Reset();
			}
		}
	}

	if (output)
	{
		UINT count = 0;
		if (SUCCEEDED(output->GetDisplayModeList(DXGI_FORMAT_B8G8R8A8_UNORM, 0, &count, nullptr)) && count > 0)
		{
			std::vector<DXGI_MODE_DESC> modes(count);
			if (SUCCEEDED(output->GetDisplayModeList(DXGI_FORMAT_B8G8R8A8_UNORM, 0, &count, &modes[0])))
			{
				for (UINT i = 0; i < count; ++i)
				{
					DX12Device::DisplayMode mode;
					mode.Width = modes[i].Width;
					mode.Height = modes[i].Height;
					DisplayModes.push_back(mode);
				}
			}
		}
	}

	if (DisplayModes.empty())
	{
		DX12Device::DisplayMode mode;
		mode.Width = (unsigned)GetSystemMetrics(SM_CXSCREEN);
		mode.Height = (unsigned)GetSystemMetrics(SM_CYSCREEN);
		DisplayModes.push_back(mode);
	}

	std::sort(DisplayModes.begin(), DisplayModes.end(), Display_Mode_Less);
	DisplayModes.erase(std::unique(DisplayModes.begin(), DisplayModes.end(), Display_Mode_Equal), DisplayModes.end());
}

bool Create_Root_Signature()
{
	// One single descriptor range per stage texture and sampler, since textures keep their own slots.
	D3D12_DESCRIPTOR_RANGE ranges[2 * DX12_MAX_STAGES];
	memset(ranges, 0, sizeof(ranges));
	for (int i = 0; i < 2 * DX12_MAX_STAGES; ++i)
	{
		ranges[i].RangeType = (i < DX12_MAX_STAGES) ? D3D12_DESCRIPTOR_RANGE_TYPE_SRV : D3D12_DESCRIPTOR_RANGE_TYPE_SAMPLER;
		ranges[i].NumDescriptors = 1;
		ranges[i].BaseShaderRegister = i % DX12_MAX_STAGES;
		ranges[i].RegisterSpace = 0;
		ranges[i].OffsetInDescriptorsFromTableStart = 0;
	}

	D3D12_ROOT_PARAMETER params[ROOT_PARAMETER_COUNT];
	memset(params, 0, sizeof(params));
	params[ROOT_VS_CONSTANTS].ParameterType = D3D12_ROOT_PARAMETER_TYPE_CBV;
	params[ROOT_VS_CONSTANTS].Descriptor.ShaderRegister = 0;
	params[ROOT_VS_CONSTANTS].ShaderVisibility = D3D12_SHADER_VISIBILITY_VERTEX;
	params[ROOT_PS_CONSTANTS].ParameterType = D3D12_ROOT_PARAMETER_TYPE_CBV;
	params[ROOT_PS_CONSTANTS].Descriptor.ShaderRegister = 1;
	params[ROOT_PS_CONSTANTS].ShaderVisibility = D3D12_SHADER_VISIBILITY_PIXEL;
	params[ROOT_GAME_PS_CONSTANTS].ParameterType = D3D12_ROOT_PARAMETER_TYPE_CBV;
	params[ROOT_GAME_PS_CONSTANTS].Descriptor.ShaderRegister = 2;
	params[ROOT_GAME_PS_CONSTANTS].ShaderVisibility = D3D12_SHADER_VISIBILITY_PIXEL;
	params[ROOT_GAME_VS_CONSTANTS].ParameterType = D3D12_ROOT_PARAMETER_TYPE_CBV;
	params[ROOT_GAME_VS_CONSTANTS].Descriptor.ShaderRegister = 3;
	params[ROOT_GAME_VS_CONSTANTS].ShaderVisibility = D3D12_SHADER_VISIBILITY_VERTEX;
	for (int i = 0; i < 2 * DX12_MAX_STAGES; ++i)
	{
		params[ROOT_TEXTURES + i].ParameterType = D3D12_ROOT_PARAMETER_TYPE_DESCRIPTOR_TABLE;
		params[ROOT_TEXTURES + i].DescriptorTable.NumDescriptorRanges = 1;
		params[ROOT_TEXTURES + i].DescriptorTable.pDescriptorRanges = &ranges[i];
		params[ROOT_TEXTURES + i].ShaderVisibility = D3D12_SHADER_VISIBILITY_PIXEL;
	}

	D3D12_ROOT_SIGNATURE_DESC desc;
	memset(&desc, 0, sizeof(desc));
	desc.NumParameters = ROOT_PARAMETER_COUNT;
	desc.pParameters = params;
	desc.Flags = D3D12_ROOT_SIGNATURE_FLAG_ALLOW_INPUT_ASSEMBLER_INPUT_LAYOUT
		| D3D12_ROOT_SIGNATURE_FLAG_DENY_HULL_SHADER_ROOT_ACCESS
		| D3D12_ROOT_SIGNATURE_FLAG_DENY_DOMAIN_SHADER_ROOT_ACCESS
		| D3D12_ROOT_SIGNATURE_FLAG_DENY_GEOMETRY_SHADER_ROOT_ACCESS;

	ComPtr<ID3DBlob> blob;
	ComPtr<ID3DBlob> errors;
	HRESULT hr = D3D12SerializeRootSignatureFunc(&desc, D3D_ROOT_SIGNATURE_VERSION_1, &blob, &errors);
	if (FAILED(hr))
	{
		WWDEBUG_SAY(("DX12: D3D12SerializeRootSignature failed (0x%08x): %s", (unsigned)hr,
			errors ? (const char *)errors->GetBufferPointer() : ""));
		return false;
	}

	hr = D3D->CreateRootSignature(0, blob->GetBufferPointer(), blob->GetBufferSize(), IID_PPV_ARGS(&RootSignature));
	if (FAILED(hr))
	{
		Log_Failure("CreateRootSignature", hr);
		return false;
	}
	return true;
}

// The 1x1 opaque white texture in SRV slot 0, bound for stages without a texture.
bool Create_White_Texture()
{
	D3D12_HEAP_PROPERTIES heap;
	memset(&heap, 0, sizeof(heap));
	heap.Type = D3D12_HEAP_TYPE_DEFAULT;

	D3D12_RESOURCE_DESC desc;
	memset(&desc, 0, sizeof(desc));
	desc.Dimension = D3D12_RESOURCE_DIMENSION_TEXTURE2D;
	desc.Width = 1;
	desc.Height = 1;
	desc.DepthOrArraySize = 1;
	desc.MipLevels = 1;
	desc.Format = DXGI_FORMAT_B8G8R8A8_UNORM;
	desc.SampleDesc.Count = 1;
	desc.Layout = D3D12_TEXTURE_LAYOUT_UNKNOWN;

	HRESULT hr = D3D->CreateCommittedResource(&heap, D3D12_HEAP_FLAG_NONE, &desc, D3D12_RESOURCE_STATE_COPY_DEST, nullptr, IID_PPV_ARGS(&WhiteTexture));
	if (FAILED(hr))
	{
		Log_Failure("CreateCommittedResource (white texture)", hr);
		return false;
	}

	D3D12_PLACED_SUBRESOURCE_FOOTPRINT footprint;
	UINT64 total = 0;
	D3D->GetCopyableFootprints(&desc, 0, 1, 0, &footprint, nullptr, nullptr, &total);

	ComPtr<ID3D12Resource> upload = Create_Upload_Buffer(total);
	if (!upload)
	{
		return false;
	}

	void * cpu = nullptr;
	D3D12_RANGE no_read = { 0, 0 };
	hr = upload->Map(0, &no_read, &cpu);
	if (FAILED(hr))
	{
		Log_Failure("Map (white texture)", hr);
		return false;
	}
	memset(cpu, 0xff, (size_t)total);
	upload->Unmap(0, nullptr);

	if (FAILED(UploadAllocator->Reset()) || FAILED(UploadList->Reset(UploadAllocator.Get(), nullptr)))
	{
		WWDEBUG_SAY(("DX12: could not reset the upload command list"));
		return false;
	}

	D3D12_TEXTURE_COPY_LOCATION dst;
	memset(&dst, 0, sizeof(dst));
	dst.pResource = WhiteTexture.Get();
	dst.Type = D3D12_TEXTURE_COPY_TYPE_SUBRESOURCE_INDEX;
	dst.SubresourceIndex = 0;

	D3D12_TEXTURE_COPY_LOCATION src;
	memset(&src, 0, sizeof(src));
	src.pResource = upload.Get();
	src.Type = D3D12_TEXTURE_COPY_TYPE_PLACED_FOOTPRINT;
	src.PlacedFootprint = footprint;

	UploadList->CopyTextureRegion(&dst, 0, 0, 0, &src, nullptr);
	Transition(UploadList.Get(), WhiteTexture.Get(), D3D12_RESOURCE_STATE_COPY_DEST, D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE);

	hr = UploadList->Close();
	if (FAILED(hr))
	{
		Log_Failure("Close (white texture)", hr);
		return false;
	}
	ID3D12CommandList * lists[] = { UploadList.Get() };
	Queue->ExecuteCommandLists(1, lists);
	Wait_For_Fence(Signal_Queue());

	D3D->CreateShaderResourceView(WhiteTexture.Get(), nullptr, SRV_CPU_Handle(0));
	SRVSlotResources[0] = WhiteTexture.Get();
	return true;
}


// The counters of the frames presented since the last DX12Device_Take_Presented_Counters (-perfLog hitch log).
DX12FrameCounters PresentedCounters;

// Adds the counters of the frame just presented to the period and starts a new frame.
void Fold_Frame_Counters()
{
	DX12FrameCounters frame;
	{
		// The texture upload counters may be updated by the texture loader thread.
		std::lock_guard<std::mutex> lock(ResourceMutex);
		frame = DX12Device_Counters;
		memset(&DX12Device_Counters, 0, sizeof(DX12Device_Counters));
	}
	{
		const unsigned long long * src = (const unsigned long long *)&frame;
		unsigned long long * dst = (unsigned long long *)&PresentedCounters;
		for (size_t i = 0; i < sizeof(DX12FrameCounters) / sizeof(unsigned long long); ++i)
		{
			dst[i] += src[i];
		}
	}

	const UINT64 now = Query_Ticks();
	const UINT64 frame_ticks = LastFoldTicks != 0 ? now - LastFoldTicks : 0;
	LastFoldTicks = now;

	LARGE_INTEGER frequency;
	QueryPerformanceFrequency(&frequency);
	const double frame_ms = frame_ticks * 1000.0 / (double)frequency.QuadPart;

	CounterPeriod & period = CountersPeriod;
	++period.Frames;
	period.FrameTicks += frame_ticks;
	period.MaxFrameTicks = std::max(period.MaxFrameTicks, frame_ticks);
	const bool long_frame = frame_ms > LongFrameLimitMs[0];
	for (int i = 0; i < LONG_FRAME_LIMITS; ++i)
	{
		if (frame_ms > LongFrameLimitMs[i])
		{
			++period.LongFrames[i];
		}
	}
	if (long_frame)
	{
		period.LostTicks += frame_ticks - (UINT64)(LongFrameLimitMs[0] * (double)frequency.QuadPart / 1000.0);
	}

	const unsigned long long * src = (const unsigned long long *)&frame;
	unsigned long long * sum = (unsigned long long *)&period.Sum;
	unsigned long long * max = (unsigned long long *)&period.Max;
	unsigned long long * long_sum = (unsigned long long *)&period.LongSum;
	for (size_t i = 0; i < sizeof(DX12FrameCounters) / sizeof(unsigned long long); ++i)
	{
		sum[i] += src[i];
		max[i] = std::max(max[i], src[i]);
		if (long_frame)
		{
			long_sum[i] += src[i];
		}
	}

	if (StatsLog && frame_ms >= StatsFrameLogMs)
	{
		const double ms_per_tick = 1000.0 / (double)frequency.QuadPart;
		fprintf(StatsLog, "long frame %llu: t=%.3f frame_ms=%.1f tex_load_ms=%.1f tex_create_ms=%.1f tex_upload_ms=%.1f tex_uploads=%llu tex_upload_kb=%.0f"
			" upload_exec=%llu upload_exec_ms=%.1f upload_record_ms=%.1f draws=%llu draw_ms=%.1f fill_ms=%.1f buffer_ms=%.1f submit_ms=%.1f present_ms=%.1f"
			" compiles=%llu compile_ms=%.1f cache_hits=%llu pso_creates=%llu pso_ms=%.1f wait_slot_ms=%.1f wait_flush_ms=%.1f\n",
			DX12Device::Get_Frame_Number(), (now - StatsLogStartTicks) * ms_per_tick / 1000.0, frame_ms,
			frame.TextureLoadTicks * ms_per_tick, frame.TextureCreateTicks * ms_per_tick, frame.TextureUploadTicks * ms_per_tick,
			frame.TextureUploads, frame.TextureUploadBytes / 1024.0,
			frame.UploadExecutes, frame.UploadExecuteTicks * ms_per_tick, frame.UploadRecordTicks * ms_per_tick,
			frame.DrawCalls, frame.DrawTicks * ms_per_tick, frame.DrawFillTicks * ms_per_tick, frame.BufferTicks * ms_per_tick,
			frame.SubmitTicks * ms_per_tick, frame.PresentTicks * ms_per_tick,
			frame.ShaderCompiles, frame.ShaderCompileTicks * ms_per_tick, frame.ShaderCacheHits,
			frame.PipelineCreates, frame.PipelineCreateTicks * ms_per_tick,
			frame.FenceWaitTicks[DX12_WAIT_FRAME_SLOT] * ms_per_tick, frame.FenceWaitTicks[DX12_WAIT_FLUSH] * ms_per_tick);
	}
}

// The first open in a process starts <user data>\dx12stats.log (or dx12stats.log in the current
// directory without a user data directory), later ones append to it.
void Open_Stats_Log()
{
	if (StatsLog)
	{
		return;
	}
	static char path[MAX_PATH] = "";
	if (!StatsLogStarted)
	{
		snprintf(path, sizeof(path), "%sdx12stats.log", UserDataDirectory);
		StatsLog = fopen(path, "w");
		StatsLogStartTicks = Query_Ticks();
	}
	else
	{
		StatsLog = fopen(path, "a");
	}
	if (!StatsLog)
	{
		WWDEBUG_SAY(("DX12: could not open %s", path));
		return;
	}
	StatsLogStarted = true;
	fprintf(StatsLog, "dx12stats.log: %s\n", path);
	fflush(StatsLog);
}

void Close_Stats_Log()
{
	if (StatsLog)
	{
		fclose(StatsLog);
		StatsLog = nullptr;
	}
}

// -dx12stats: timestamps of the parts of a frame (DX12Device::Mark_GPU_Time).
enum { GPU_MARKS = 32 };
struct GPUTimeFrame
{
	const char * Names[GPU_MARKS];
	unsigned Count;
};
GPUTimeFrame GPUTimeFrames[FRAME_COUNT];
ComPtr<ID3D12QueryHeap> GPUTimeHeap;
ComPtr<ID3D12Resource> GPUTimeResults;
std::map<std::string, UINT64> GPUTimeSums;
unsigned GPUTimeSumFrames = 0;

void Prepare_GPU_Times()
{
	if (!DX12Device_Stats)
	{
		return;
	}
	if (!GPUTimeResults)
	{
		D3D12_QUERY_HEAP_DESC desc = { D3D12_QUERY_HEAP_TYPE_TIMESTAMP, FRAME_COUNT * GPU_MARKS, 0 };
		D3D12_HEAP_PROPERTIES heap;
		memset(&heap, 0, sizeof(heap));
		heap.Type = D3D12_HEAP_TYPE_READBACK;
		D3D12_RESOURCE_DESC buffer;
		memset(&buffer, 0, sizeof(buffer));
		buffer.Dimension = D3D12_RESOURCE_DIMENSION_BUFFER;
		buffer.Width = desc.Count * sizeof(UINT64);
		buffer.Height = 1;
		buffer.DepthOrArraySize = 1;
		buffer.MipLevels = 1;
		buffer.SampleDesc.Count = 1;
		buffer.Layout = D3D12_TEXTURE_LAYOUT_ROW_MAJOR;
		if (FAILED(D3D->CreateQueryHeap(&desc, IID_PPV_ARGS(&GPUTimeHeap)))
			|| FAILED(D3D->CreateCommittedResource(&heap, D3D12_HEAP_FLAG_NONE, &buffer, D3D12_RESOURCE_STATE_COPY_DEST,
				nullptr, IID_PPV_ARGS(&GPUTimeResults))))
		{
			GPUTimeHeap.Reset();
			GPUTimeResults.Reset();
			return;
		}
	}

	// The fence of this slot has passed, so the results of its last frame are there.
	GPUTimeFrame & frame = GPUTimeFrames[FrameIndex];
	if (frame.Count > 1)
	{
		const D3D12_RANGE range = { FrameIndex * GPU_MARKS * sizeof(UINT64), (FrameIndex * GPU_MARKS + frame.Count) * sizeof(UINT64) };
		const D3D12_RANGE nothing = { 0, 0 };
		UINT64 * data = nullptr;
		if (SUCCEEDED(GPUTimeResults->Map(0, &range, (void **)&data)))
		{
			const UINT64 * times = data + FrameIndex * GPU_MARKS;
			for (unsigned i = 0; i + 1 < frame.Count; ++i)
			{
				GPUTimeSums[frame.Names[i]] += times[i + 1] > times[i] ? times[i + 1] - times[i] : 0;
			}
			++GPUTimeSumFrames;
			GPUTimeResults->Unmap(0, &nothing);
		}
	}
	frame.Count = 0;
}

void Finish_GPU_Times()
{
	GPUTimeFrame & frame = GPUTimeFrames[FrameIndex];
	if (GPUTimeResults && frame.Count != 0)
	{
		const unsigned first = FrameIndex * GPU_MARKS;
		CommandList->ResolveQueryData(GPUTimeHeap.Get(), D3D12_QUERY_TYPE_TIMESTAMP, first, frame.Count, GPUTimeResults.Get(), first * sizeof(UINT64));
	}
}

// Appends the averages of the period.
int Write_GPU_Times(char * line, int size)
{
	UINT64 frequency = 0;
	int length = 0;
	if (GPUTimeSumFrames != 0 && SUCCEEDED(Queue->GetTimestampFrequency(&frequency)) && frequency != 0)
	{
		UINT64 total = 0;
		for (std::map<std::string, UINT64>::const_iterator it = GPUTimeSums.begin(); it != GPUTimeSums.end() && length < size; ++it)
		{
			total += it->second;
			length += snprintf(line + length, size - length, " gpu_%s_ms=%.3f", it->first.c_str(), it->second * 1000.0 / frequency / GPUTimeSumFrames);
		}
		if (length < size)
		{
			length += snprintf(line + length, size - length, " gpu_ms=%.3f", total * 1000.0 / frequency / GPUTimeSumFrames);
		}
	}
	GPUTimeSums.clear();
	GPUTimeSumFrames = 0;
	return length;
}

// Writes one line with the per-frame averages of the period (times in milliseconds, with the largest
// single frame as _max) to dx12debug.log and starts a new period. Only with -dx12debug.
void Write_Counters(const char * label, unsigned long long frame_number)
{
	const CounterPeriod period = CountersPeriod;
	CountersPeriod = CounterPeriod();
	if (!DebugLog && !StatsLog)
	{
		return;
	}

	LARGE_INTEGER frequency;
	QueryPerformanceFrequency(&frequency);
	const double ms_per_tick = 1000.0 / (double)frequency.QuadPart;
	const double frames = period.Frames > 0 ? (double)period.Frames : 1.0;
	const DX12FrameCounters & s = period.Sum;

	char line[4096];
	int length = snprintf(line, sizeof(line),
		"%s %llu: counters frames=%u draws=%.1f skipped=%.1f pso_binds=%.1f pso_creates=%.2f pso_ms=%.3f pso_ms_max=%.3f"
		" compiles=%.2f compile_ms=%.3f compile_ms_max=%.3f shader_cache_hits=%.2f shader_cache_stores=%.2f const_uploads=%.1f const_reuses=%.1f const_kb=%.1f"
		" frame_mem_kb=%.1f buf_full_copies=%.1f buf_full_kb=%.1f buf_lock_copies=%.1f buf_lock_kb=%.1f"
		" tex_uploads=%.2f tex_upload_kb=%.1f srv_writes=%.2f samplers=%.2f root_sets=%.1f root_sets_skipped=%.1f barriers=%.1f",
		label, frame_number, period.Frames,
		s.DrawCalls / frames, (s.DrawCalls - s.DrawsRecorded) / frames, s.PipelineBinds / frames,
		s.PipelineCreates / frames, s.PipelineCreateTicks * ms_per_tick / frames, period.Max.PipelineCreateTicks * ms_per_tick,
		s.ShaderCompiles / frames, s.ShaderCompileTicks * ms_per_tick / frames, period.Max.ShaderCompileTicks * ms_per_tick,
		s.ShaderCacheHits / frames, s.ShaderCacheStores / frames,
		s.ConstantUploads / frames, s.ConstantReuses / frames, s.ConstantBytes / 1024.0 / frames,
		s.FrameMemoryBytes / 1024.0 / frames, s.BufferFullCopies / frames, s.BufferFullCopyBytes / 1024.0 / frames,
		s.BufferLockCopies / frames, s.BufferLockCopyBytes / 1024.0 / frames,
		s.TextureUploads / frames, s.TextureUploadBytes / 1024.0 / frames, s.SRVWrites / frames, s.SamplerCreates / frames,
		s.RootParameterSets / frames, s.RootParameterSetsSkipped / frames, s.Barriers / frames);

	static const char * const site_names[DX12_WAIT_SITE_COUNT] = { "slot", "upload", "flush", "other" };
	for (int site = 0; site < DX12_WAIT_SITE_COUNT && length > 0 && length < (int)sizeof(line); ++site)
	{
		length += snprintf(line + length, sizeof(line) - length, " wait_%s=%.2f wait_%s_ms=%.3f wait_%s_ms_max=%.3f",
			site_names[site], s.FenceWaits[site] / frames,
			site_names[site], s.FenceWaitTicks[site] * ms_per_tick / frames,
			site_names[site], period.Max.FenceWaitTicks[site] * ms_per_tick);
	}
	if (length > 0 && length < (int)sizeof(line))
	{
		length += Write_GPU_Times(line + length, (int)sizeof(line) - length);
	}
	if (length > 0 && length < (int)sizeof(line))
	{
		length += snprintf(line + length, sizeof(line) - length, " present_ms=%.3f present_ms_max=%.3f",
			s.PresentTicks * ms_per_tick / frames, period.Max.PresentTicks * ms_per_tick);
	}

	// Frame times and the sections of the frame: per-frame average, largest single frame, and the
	// average over the frames longer than the first limit (long_).
	if (length > 0 && length < (int)sizeof(line))
	{
		length += snprintf(line + length, sizeof(line) - length,
			" frame_ms=%.2f frame_ms_max=%.1f long33=%u long50=%u long100=%u long250=%u lost_ms=%.0f upload_execs=%.2f",
			period.FrameTicks * ms_per_tick / frames, period.MaxFrameTicks * ms_per_tick,
			period.LongFrames[0], period.LongFrames[1], period.LongFrames[2], period.LongFrames[3],
			period.LostTicks * ms_per_tick, s.UploadExecutes / frames);
	}
	struct Section { const char * name; size_t offset; };
	static const Section sections[] = {
		{ "tex_load", offsetof(DX12FrameCounters, TextureLoadTicks) },
		{ "tex_create", offsetof(DX12FrameCounters, TextureCreateTicks) },
		{ "tex_upload", offsetof(DX12FrameCounters, TextureUploadTicks) },
		{ "upload_exec", offsetof(DX12FrameCounters, UploadExecuteTicks) },
		{ "upload_record", offsetof(DX12FrameCounters, UploadRecordTicks) },
		{ "draw", offsetof(DX12FrameCounters, DrawTicks) },
		{ "fill", offsetof(DX12FrameCounters, DrawFillTicks) },
		{ "buffer", offsetof(DX12FrameCounters, BufferTicks) },
		{ "submit", offsetof(DX12FrameCounters, SubmitTicks) },
		{ "compile", offsetof(DX12FrameCounters, ShaderCompileTicks) },
		{ "pso", offsetof(DX12FrameCounters, PipelineCreateTicks) },
	};
	const double long_frames = period.LongFrames[0] > 0 ? (double)period.LongFrames[0] : 1.0;
	for (size_t i = 0; i < sizeof(sections) / sizeof(sections[0]) && length > 0 && length < (int)sizeof(line); ++i)
	{
		const unsigned long long sum = *(const unsigned long long *)((const char *)&period.Sum + sections[i].offset);
		const unsigned long long max = *(const unsigned long long *)((const char *)&period.Max + sections[i].offset);
		const unsigned long long long_sum = *(const unsigned long long *)((const char *)&period.LongSum + sections[i].offset);
		length += snprintf(line + length, sizeof(line) - length, " %s_ms=%.3f %s_ms_max=%.1f long_%s_ms=%.1f",
			sections[i].name, sum * ms_per_tick / frames, sections[i].name, max * ms_per_tick,
			sections[i].name, long_sum * ms_per_tick / long_frames);
	}

	Debug_Log("%s", line);
	if (StatsLog)
	{
		fprintf(StatsLog, "%s t=%.3f\n", line, (Query_Ticks() - StatsLogStartTicks) * ms_per_tick / 1000.0);
		fflush(StatsLog);
	}
}

// Gamma pass ---------------------------------------------------------------------------------------

const char * const GammaShaderSource =
	"Texture2D<float4> Scene : register(t0);\n"
	"Texture2D<float4> Ramp : register(t1);\n"
	"struct VSOut { float4 Position : SV_Position; };\n"
	"VSOut VSMain(uint id : SV_VertexID)\n"
	"{\n"
	"	// One triangle that covers the whole target.\n"
	"	float2 uv = float2((id << 1) & 2, id & 2);\n"
	"	VSOut o;\n"
	"	o.Position = float4(uv * float2(2.0, -2.0) + float2(-1.0, 1.0), 0.0, 1.0);\n"
	"	return o;\n"
	"}\n"
	"float4 PSMain(VSOut i) : SV_Target\n"
	"{\n"
	"	float4 c = Scene.Load(int3(i.Position.xy, 0));\n"
	"	int3 index = int3(round(saturate(c.rgb) * 255.0));\n"
	"	float r = Ramp.Load(int3(index.r, 0, 0)).r;\n"
	"	float g = Ramp.Load(int3(index.g, 0, 0)).g;\n"
	"	float b = Ramp.Load(int3(index.b, 0, 0)).b;\n"
	"	return float4(r, g, b, c.a);\n"
	"}\n";

// The root signature and pipeline state of the gamma pass: two SRV tables (t0 scene copy, t1 ramp),
// no samplers, no input layout, no depth.
bool Create_Gamma_Pipeline()
{
	D3D12_DESCRIPTOR_RANGE ranges[2];
	memset(ranges, 0, sizeof(ranges));
	D3D12_ROOT_PARAMETER params[2];
	memset(params, 0, sizeof(params));
	for (int i = 0; i < 2; ++i)
	{
		ranges[i].RangeType = D3D12_DESCRIPTOR_RANGE_TYPE_SRV;
		ranges[i].NumDescriptors = 1;
		ranges[i].BaseShaderRegister = i;
		params[i].ParameterType = D3D12_ROOT_PARAMETER_TYPE_DESCRIPTOR_TABLE;
		params[i].DescriptorTable.NumDescriptorRanges = 1;
		params[i].DescriptorTable.pDescriptorRanges = &ranges[i];
		params[i].ShaderVisibility = D3D12_SHADER_VISIBILITY_PIXEL;
	}

	D3D12_ROOT_SIGNATURE_DESC root_desc;
	memset(&root_desc, 0, sizeof(root_desc));
	root_desc.NumParameters = 2;
	root_desc.pParameters = params;
	root_desc.Flags = D3D12_ROOT_SIGNATURE_FLAG_DENY_HULL_SHADER_ROOT_ACCESS
		| D3D12_ROOT_SIGNATURE_FLAG_DENY_DOMAIN_SHADER_ROOT_ACCESS
		| D3D12_ROOT_SIGNATURE_FLAG_DENY_GEOMETRY_SHADER_ROOT_ACCESS;

	ComPtr<ID3DBlob> blob;
	ComPtr<ID3DBlob> errors;
	HRESULT hr = D3D12SerializeRootSignatureFunc(&root_desc, D3D_ROOT_SIGNATURE_VERSION_1, &blob, &errors);
	if (FAILED(hr))
	{
		Log_Failure("D3D12SerializeRootSignature (gamma)", hr);
		return false;
	}
	hr = D3D->CreateRootSignature(0, blob->GetBufferPointer(), blob->GetBufferSize(), IID_PPV_ARGS(&GammaRootSignature));
	if (FAILED(hr))
	{
		Log_Failure("CreateRootSignature (gamma)", hr);
		return false;
	}

	ComPtr<ID3DBlob> vs = Compile_Shader(GammaShaderSource, "gamma", "VSMain", "vs_5_0");
	ComPtr<ID3DBlob> ps = Compile_Shader(GammaShaderSource, "gamma", "PSMain", "ps_5_0");
	if (!vs || !ps)
	{
		return false;
	}

	D3D12_GRAPHICS_PIPELINE_STATE_DESC desc;
	memset(&desc, 0, sizeof(desc));
	desc.pRootSignature = GammaRootSignature.Get();
	desc.VS.pShaderBytecode = vs->GetBufferPointer();
	desc.VS.BytecodeLength = vs->GetBufferSize();
	desc.PS.pShaderBytecode = ps->GetBufferPointer();
	desc.PS.BytecodeLength = ps->GetBufferSize();
	D3D12_RENDER_TARGET_BLEND_DESC & blend = desc.BlendState.RenderTarget[0];
	blend.BlendEnable = FALSE;
	blend.LogicOpEnable = FALSE;
	blend.SrcBlend = D3D12_BLEND_ONE;
	blend.DestBlend = D3D12_BLEND_ZERO;
	blend.BlendOp = D3D12_BLEND_OP_ADD;
	blend.SrcBlendAlpha = D3D12_BLEND_ONE;
	blend.DestBlendAlpha = D3D12_BLEND_ZERO;
	blend.BlendOpAlpha = D3D12_BLEND_OP_ADD;
	blend.LogicOp = D3D12_LOGIC_OP_NOOP;
	blend.RenderTargetWriteMask = D3D12_COLOR_WRITE_ENABLE_ALL;
	desc.SampleMask = 0xffffffff;
	desc.RasterizerState.FillMode = D3D12_FILL_MODE_SOLID;
	desc.RasterizerState.CullMode = D3D12_CULL_MODE_NONE;
	desc.RasterizerState.DepthClipEnable = TRUE;
	desc.DepthStencilState.DepthEnable = FALSE;
	desc.DepthStencilState.DepthWriteMask = D3D12_DEPTH_WRITE_MASK_ZERO;
	desc.DepthStencilState.DepthFunc = D3D12_COMPARISON_FUNC_ALWAYS;
	desc.DepthStencilState.StencilEnable = FALSE;
	desc.IBStripCutValue = D3D12_INDEX_BUFFER_STRIP_CUT_VALUE_DISABLED;
	desc.PrimitiveTopologyType = D3D12_PRIMITIVE_TOPOLOGY_TYPE_TRIANGLE;
	desc.NumRenderTargets = 1;
	desc.RTVFormats[0] = DXGI_FORMAT_B8G8R8A8_UNORM;
	desc.DSVFormat = DXGI_FORMAT_UNKNOWN;
	desc.SampleDesc.Count = 1;

	hr = D3D->CreateGraphicsPipelineState(&desc, IID_PPV_ARGS(&GammaPipelineState));
	if (FAILED(hr))
	{
		Log_Failure("CreateGraphicsPipelineState (gamma)", hr);
		return false;
	}
	return true;
}

ComPtr<ID3D12Resource> Create_Gamma_Texture(unsigned width, unsigned height, DXGI_FORMAT format, D3D12_RESOURCE_STATES state)
{
	D3D12_HEAP_PROPERTIES heap;
	memset(&heap, 0, sizeof(heap));
	heap.Type = D3D12_HEAP_TYPE_DEFAULT;

	D3D12_RESOURCE_DESC desc;
	memset(&desc, 0, sizeof(desc));
	desc.Dimension = D3D12_RESOURCE_DIMENSION_TEXTURE2D;
	desc.Width = width;
	desc.Height = height;
	desc.DepthOrArraySize = 1;
	desc.MipLevels = 1;
	desc.Format = format;
	desc.SampleDesc.Count = 1;
	desc.Layout = D3D12_TEXTURE_LAYOUT_UNKNOWN;

	ComPtr<ID3D12Resource> resource;
	HRESULT hr = D3D->CreateCommittedResource(&heap, D3D12_HEAP_FLAG_NONE, &desc, state, nullptr, IID_PPV_ARGS(&resource));
	if (FAILED(hr))
	{
		Log_Failure("CreateCommittedResource (gamma)", hr);
		return nullptr;
	}
	return resource;
}

// Releases the gamma pass resources. While the device lives the GPU may still use them, so they go
// through the deferred release; at shutdown (device pointer cleared) they are released at once.
void Release_Gamma_Resources()
{
	if (GammaScratch)
	{
		DX12Device::Release_When_Idle(GammaScratch.Detach());
	}
	if (GammaLUT)
	{
		DX12Device::Release_When_Idle(GammaLUT.Detach());
	}
	if (GammaScratchSlot)
	{
		DX12Device::Free_SRV_Slot(GammaScratchSlot);
	}
	if (GammaLUTSlot)
	{
		DX12Device::Free_SRV_Slot(GammaLUTSlot);
	}
	GammaScratchSlot = 0;
	GammaLUTSlot = 0;
	GammaScratchWidth = 0;
	GammaScratchHeight = 0;
	GammaPipelineState.Reset();
	GammaRootSignature.Reset();
	GammaLUTDirty = true;
	GammaFailed = false;
}

// Creates what the gamma pass needs for a back buffer of the given size: the pipeline and the ramp
// texture once, and a scratch texture that follows the back buffer size (resize, device reset).
bool Prepare_Gamma_Resources(unsigned width, unsigned height)
{
	if (!GammaPipelineState && !Create_Gamma_Pipeline())
	{
		return false;
	}

	if (!GammaLUT)
	{
		GammaLUT = Create_Gamma_Texture(256, 1, DXGI_FORMAT_R16G16B16A16_UNORM, D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE);
		GammaLUTSlot = GammaLUT ? DX12Device::Allocate_SRV_Slot() : 0;
		if (!GammaLUTSlot)
		{
			return false;
		}
		D3D->CreateShaderResourceView(GammaLUT.Get(), nullptr, SRV_CPU_Handle(GammaLUTSlot));
		SRVSlotResources[GammaLUTSlot] = GammaLUT.Get();
		GammaLUTDirty = true;
	}

	if (!GammaScratch || GammaScratchWidth != width || GammaScratchHeight != height)
	{
		// A frame in flight may still read the old scratch texture: release it deferred and describe
		// the new one in a new slot.
		if (GammaScratch)
		{
			DX12Device::Release_When_Idle(GammaScratch.Detach());
		}
		if (GammaScratchSlot)
		{
			DX12Device::Free_SRV_Slot(GammaScratchSlot);
			GammaScratchSlot = 0;
		}
		GammaScratch = Create_Gamma_Texture(width, height, DXGI_FORMAT_B8G8R8A8_UNORM, D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE);
		GammaScratchSlot = GammaScratch ? DX12Device::Allocate_SRV_Slot() : 0;
		if (!GammaScratchSlot)
		{
			return false;
		}
		D3D->CreateShaderResourceView(GammaScratch.Get(), nullptr, SRV_CPU_Handle(GammaScratchSlot));
		SRVSlotResources[GammaScratchSlot] = GammaScratch.Get();
		GammaScratchWidth = width;
		GammaScratchHeight = height;
	}
	return true;
}

// Records the ramp upload into the frame being recorded when the ramp changed.
// Ramp texture: PIXEL_SHADER_RESOURCE -> COPY_DEST -> PIXEL_SHADER_RESOURCE.
bool Record_Gamma_LUT_Upload()
{
	if (!GammaLUTDirty)
	{
		return true;
	}

	D3D12_RESOURCE_DESC desc = GammaLUT->GetDesc();
	D3D12_PLACED_SUBRESOURCE_FOOTPRINT footprint;
	UINT64 total = 0;
	D3D->GetCopyableFootprints(&desc, 0, 1, 0, &footprint, nullptr, nullptr, &total);

	ComPtr<ID3D12Resource> upload = Create_Upload_Buffer(total);
	if (!upload)
	{
		return false;
	}
	void * cpu = nullptr;
	D3D12_RANGE no_read = { 0, 0 };
	if (FAILED(upload->Map(0, &no_read, &cpu)))
	{
		return false;
	}
	unsigned short * texels = (unsigned short *)((unsigned char *)cpu + footprint.Offset);
	for (int i = 0; i < 256; ++i)
	{
		texels[i * 4 + 0] = GammaRamp[0][i];
		texels[i * 4 + 1] = GammaRamp[1][i];
		texels[i * 4 + 2] = GammaRamp[2][i];
		texels[i * 4 + 3] = 0xffff;
	}
	upload->Unmap(0, nullptr);

	D3D12_TEXTURE_COPY_LOCATION dst;
	memset(&dst, 0, sizeof(dst));
	dst.pResource = GammaLUT.Get();
	dst.Type = D3D12_TEXTURE_COPY_TYPE_SUBRESOURCE_INDEX;
	D3D12_TEXTURE_COPY_LOCATION src;
	memset(&src, 0, sizeof(src));
	src.pResource = upload.Get();
	src.Type = D3D12_TEXTURE_COPY_TYPE_PLACED_FOOTPRINT;
	src.PlacedFootprint = footprint;

	Transition(CommandList.Get(), GammaLUT.Get(), D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE, D3D12_RESOURCE_STATE_COPY_DEST);
	CommandList->CopyTextureRegion(&dst, 0, 0, 0, &src, nullptr);
	Transition(CommandList.Get(), GammaLUT.Get(), D3D12_RESOURCE_STATE_COPY_DEST, D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE);

	// Released once the GPU has finished this frame.
	DX12Device::Release_When_Idle(upload.Detach());
	GammaLUTDirty = false;
	return true;
}

// The gamma pass, for a frame that is presented, after everything is drawn and while the back buffer
// is still in the RENDER_TARGET state. With the identity ramp it does nothing at all. Otherwise:
//   back buffer RENDER_TARGET -> COPY_SOURCE, scratch PIXEL_SHADER_RESOURCE -> COPY_DEST,
//   CopyResource(scratch, back buffer),
//   back buffer COPY_SOURCE -> RENDER_TARGET, scratch COPY_DEST -> PIXEL_SHADER_RESOURCE,
//   one full-screen triangle reads the scratch copy and the ramp and writes the back buffer
//   (color through the ramp, alpha unchanged).
// The back buffer then goes to PRESENT as before. Screenshots read the presented back buffer between
// frames (Read_Back_Buffer: F12 and -shotFrames), so they include the curve, as intended.
void Apply_Gamma_Pass()
{
	if (GammaRampIsIdentity || GammaFailed || !Recording || !FrameHasRenderTarget)
	{
		return;
	}

	ID3D12Resource * back_buffer = BackBuffers[BackBufferIndex].Get();
	if (!back_buffer)
	{
		return;
	}
	const D3D12_RESOURCE_DESC back_desc = back_buffer->GetDesc();
	if (back_desc.Format != DXGI_FORMAT_B8G8R8A8_UNORM)
	{
		return;
	}
	if (!Prepare_Gamma_Resources((unsigned)back_desc.Width, back_desc.Height) || !Record_Gamma_LUT_Upload())
	{
		WWDEBUG_SAY(("DX12: the gamma pass could not be set up; brightness is not applied"));
		Debug_Log("frame %llu: the gamma pass could not be set up", DX12Device::Get_Frame_Number());
		GammaFailed = true;
		return;
	}

	Trail_Operation("brightness");
	D3D12_RESOURCE_BARRIER barriers[2];
	barriers[0] = Make_Transition(back_buffer, D3D12_RESOURCE_STATE_RENDER_TARGET, D3D12_RESOURCE_STATE_COPY_SOURCE);
	barriers[1] = Make_Transition(GammaScratch.Get(), D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE, D3D12_RESOURCE_STATE_COPY_DEST);
	CommandList->ResourceBarrier(2, barriers);
	DX12Device_Counters.Barriers += 2;
	CommandList->CopyResource(GammaScratch.Get(), back_buffer);
	barriers[0] = Make_Transition(back_buffer, D3D12_RESOURCE_STATE_COPY_SOURCE, D3D12_RESOURCE_STATE_RENDER_TARGET);
	barriers[1] = Make_Transition(GammaScratch.Get(), D3D12_RESOURCE_STATE_COPY_DEST, D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE);
	CommandList->ResourceBarrier(2, barriers);
	DX12Device_Counters.Barriers += 2;

	D3D12_CPU_DESCRIPTOR_HANDLE rtv = RTV_Handle(BackBufferIndex);
	CommandList->OMSetRenderTargets(1, &rtv, FALSE, nullptr);

	D3D12_VIEWPORT viewport;
	viewport.TopLeftX = 0.0f;
	viewport.TopLeftY = 0.0f;
	viewport.Width = (float)back_desc.Width;
	viewport.Height = (float)back_desc.Height;
	viewport.MinDepth = 0.0f;
	viewport.MaxDepth = 1.0f;
	D3D12_RECT scissor = { 0, 0, (LONG)back_desc.Width, (LONG)back_desc.Height };
	CommandList->RSSetViewports(1, &viewport);
	CommandList->RSSetScissorRects(1, &scissor);

	ID3D12DescriptorHeap * heaps[] = { SRVHeap.Get(), SamplerHeap.Get() };
	CommandList->SetDescriptorHeaps(2, heaps);
	CommandList->SetGraphicsRootSignature(GammaRootSignature.Get());
	Invalidate_Draw_Bindings();
	CommandList->SetPipelineState(GammaPipelineState.Get());
	CommandList->SetGraphicsRootDescriptorTable(0, SRV_GPU_Handle(GammaScratchSlot));
	CommandList->SetGraphicsRootDescriptorTable(1, SRV_GPU_Handle(GammaLUTSlot));
	DX12Device_Counters.RootParameterSets += 2;
	CommandList->IASetPrimitiveTopology(D3D_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
	CommandList->DrawInstanced(3, 1, 0, 0);

	// The frame ends right after this; the next command list starts from Restore_Command_List_State.
	BoundPipelineState = nullptr;
	BoundTopology = D3D_PRIMITIVE_TOPOLOGY_UNDEFINED;
}

// Scene look ---------------------------------------------------------------------------------------
//
// One pass over the finished 3D picture, before the interface is drawn: soft shading where things
// touch or stand close together (from the depth buffer), local contrast, and light and color.

enum { LOOK_SCENE, LOOK_SHADE, LOOK_WIDE, LOOK_WIDE2, LOOK_TARGETS };
enum { LOOK_PASS_SHADE, LOOK_PASS_WIDE, LOOK_PASS_BLUR, LOOK_PASS_FINAL, LOOK_PASSES };

struct LookTarget
{
	ComPtr<ID3D12Resource> Resource;
	unsigned SRV = 0;
	unsigned RTV = 0;
	unsigned Width = 0;
	unsigned Height = 0;
};

LookTarget LookTargets[LOOK_TARGETS];
unsigned LookDepthSlot = 0;

// A copy of the depth buffer, taken while the frame is drawn.
struct LookDepth
{
	ComPtr<ID3D12Resource> Resource;
	unsigned SRV = 0;
	bool Ready = false;		// taken in this frame
};
LookDepth LookGround;		// the bare ground, before anything is drawn on it
LookDepth LookSolid;		// everything but the trees
ComPtr<ID3D12RootSignature> LookRootSignature;
ComPtr<ID3D12PipelineState> LookPipelines[LOOK_PASSES];
bool LookFailed = false;

const DXGI_FORMAT LookFormats[LOOK_PASSES] =
{
	DXGI_FORMAT_R16G16B16A16_FLOAT, DXGI_FORMAT_R16G16B16A16_FLOAT, DXGI_FORMAT_R16G16B16A16_FLOAT, DXGI_FORMAT_B8G8R8A8_UNORM
};

bool Create_Look_Pipelines()
{
	D3D12_DESCRIPTOR_RANGE ranges[7];
	memset(ranges, 0, sizeof(ranges));
	D3D12_ROOT_PARAMETER params[8];
	memset(params, 0, sizeof(params));
	for (int i = 0; i < 7; ++i)
	{
		ranges[i].RangeType = D3D12_DESCRIPTOR_RANGE_TYPE_SRV;
		ranges[i].NumDescriptors = 1;
		ranges[i].BaseShaderRegister = i;
		params[i].ParameterType = D3D12_ROOT_PARAMETER_TYPE_DESCRIPTOR_TABLE;
		params[i].DescriptorTable.NumDescriptorRanges = 1;
		params[i].DescriptorTable.pDescriptorRanges = &ranges[i];
		params[i].ShaderVisibility = D3D12_SHADER_VISIBILITY_PIXEL;
	}
	params[7].ParameterType = D3D12_ROOT_PARAMETER_TYPE_32BIT_CONSTANTS;
	params[7].Constants.Num32BitValues = 20;
	params[7].ShaderVisibility = D3D12_SHADER_VISIBILITY_PIXEL;

	D3D12_STATIC_SAMPLER_DESC sampler;
	memset(&sampler, 0, sizeof(sampler));
	sampler.Filter = D3D12_FILTER_MIN_MAG_LINEAR_MIP_POINT;
	sampler.AddressU = sampler.AddressV = sampler.AddressW = D3D12_TEXTURE_ADDRESS_MODE_CLAMP;
	sampler.ComparisonFunc = D3D12_COMPARISON_FUNC_NEVER;
	sampler.MaxLOD = D3D12_FLOAT32_MAX;
	sampler.ShaderVisibility = D3D12_SHADER_VISIBILITY_PIXEL;

	D3D12_ROOT_SIGNATURE_DESC root_desc;
	memset(&root_desc, 0, sizeof(root_desc));
	root_desc.NumParameters = 8;
	root_desc.pParameters = params;
	root_desc.NumStaticSamplers = 1;
	root_desc.pStaticSamplers = &sampler;

	ComPtr<ID3DBlob> blob;
	ComPtr<ID3DBlob> errors;
	HRESULT hr = D3D12SerializeRootSignatureFunc(&root_desc, D3D_ROOT_SIGNATURE_VERSION_1, &blob, &errors);
	if (SUCCEEDED(hr))
	{
		hr = D3D->CreateRootSignature(0, blob->GetBufferPointer(), blob->GetBufferSize(), IID_PPV_ARGS(&LookRootSignature));
	}
	if (FAILED(hr))
	{
		Log_Failure("CreateRootSignature (look)", hr);
		return false;
	}

	static const char * const entries[LOOK_PASSES] = { "PSShade", "PSWide", "PSBlur", "PSFinal" };
	ComPtr<ID3DBlob> vs = Compile_Shader(LookShaderSource, "look", "VSMain", "vs_5_0");
	for (int pass = 0; pass < LOOK_PASSES; ++pass)
	{
		ComPtr<ID3DBlob> ps = Compile_Shader(LookShaderSource, "look", entries[pass], "ps_5_0");
		if (!vs || !ps)
		{
			return false;
		}
		D3D12_GRAPHICS_PIPELINE_STATE_DESC desc;
		memset(&desc, 0, sizeof(desc));
		desc.pRootSignature = LookRootSignature.Get();
		desc.VS.pShaderBytecode = vs->GetBufferPointer();
		desc.VS.BytecodeLength = vs->GetBufferSize();
		desc.PS.pShaderBytecode = ps->GetBufferPointer();
		desc.PS.BytecodeLength = ps->GetBufferSize();
		D3D12_RENDER_TARGET_BLEND_DESC & blend = desc.BlendState.RenderTarget[0];
		blend.SrcBlend = D3D12_BLEND_ONE;
		blend.DestBlend = D3D12_BLEND_ZERO;
		blend.BlendOp = D3D12_BLEND_OP_ADD;
		blend.SrcBlendAlpha = D3D12_BLEND_ONE;
		blend.DestBlendAlpha = D3D12_BLEND_ZERO;
		blend.BlendOpAlpha = D3D12_BLEND_OP_ADD;
		blend.LogicOp = D3D12_LOGIC_OP_NOOP;
		blend.RenderTargetWriteMask = D3D12_COLOR_WRITE_ENABLE_ALL;
		desc.SampleMask = 0xffffffff;
		desc.RasterizerState.FillMode = D3D12_FILL_MODE_SOLID;
		desc.RasterizerState.CullMode = D3D12_CULL_MODE_NONE;
		desc.RasterizerState.DepthClipEnable = TRUE;
		desc.DepthStencilState.DepthFunc = D3D12_COMPARISON_FUNC_ALWAYS;
		desc.PrimitiveTopologyType = D3D12_PRIMITIVE_TOPOLOGY_TYPE_TRIANGLE;
		desc.NumRenderTargets = 1;
		desc.RTVFormats[0] = LookFormats[pass];
		desc.DSVFormat = DXGI_FORMAT_UNKNOWN;
		desc.SampleDesc.Count = 1;
		hr = D3D->CreateGraphicsPipelineState(&desc, IID_PPV_ARGS(&LookPipelines[pass]));
		if (FAILED(hr))
		{
			Log_Failure("CreateGraphicsPipelineState (look)", hr);
			return false;
		}
	}
	return true;
}

void Release_Look_Target(LookTarget & target)
{
	if (target.Resource)
	{
		DX12Device::Release_When_Idle(target.Resource.Detach());
	}
	if (target.SRV)
	{
		DX12Device::Free_SRV_Slot(target.SRV);
	}
	if (target.RTV)
	{
		DX12Device::Free_RTV_Slot(target.RTV);
	}
	target.SRV = target.RTV = target.Width = target.Height = 0;
}

void Release_Look_Depth(LookDepth & depth)
{
	if (depth.Resource)
	{
		DX12Device::Release_When_Idle(depth.Resource.Detach());
	}
	if (depth.SRV)
	{
		DX12Device::Free_SRV_Slot(depth.SRV);
	}
	depth.SRV = 0;
	depth.Ready = false;
}

// The sizes follow the back buffer, and the depth view belongs to the depth buffer, so both go when
// the back buffer is resized.
void Release_Look_Targets()
{
	for (int i = 0; i < LOOK_TARGETS; ++i)
	{
		Release_Look_Target(LookTargets[i]);
	}
	if (LookDepthSlot)
	{
		DX12Device::Free_SRV_Slot(LookDepthSlot);
		LookDepthSlot = 0;
	}
	Release_Look_Depth(LookGround);
	Release_Look_Depth(LookSolid);
}

unsigned Create_Look_Depth_View(ID3D12Resource * depth)
{
	unsigned slot = DX12Device::Allocate_SRV_Slot();
	if (slot)
	{
		D3D12_SHADER_RESOURCE_VIEW_DESC view;
		memset(&view, 0, sizeof(view));
		view.Format = DXGI_FORMAT_R24_UNORM_X8_TYPELESS;
		view.ViewDimension = D3D12_SRV_DIMENSION_TEXTURE2D;
		view.Shader4ComponentMapping = D3D12_DEFAULT_SHADER_4_COMPONENT_MAPPING;
		view.Texture2D.MipLevels = 1;
		D3D->CreateShaderResourceView(depth, &view, SRV_CPU_Handle(slot));
		SRVSlotResources[slot] = depth;
	}
	return slot;
}

// Only the back buffer with its own depth buffer gets the look.
bool Can_Draw_Look()
{
	return !LookFailed && Recording && FrameHasRenderTarget && !TargetColor && !TargetDepth && TargetHasDepth && DepthBuffer;
}

void Keep_Look_Depth(LookDepth & depth)
{
	if (!Can_Draw_Look())
	{
		return;
	}
	if (!depth.Resource)
	{
		D3D12_HEAP_PROPERTIES heap;
		memset(&heap, 0, sizeof(heap));
		heap.Type = D3D12_HEAP_TYPE_DEFAULT;
		const D3D12_RESOURCE_DESC desc = DepthBuffer->GetDesc();
		HRESULT hr = D3D->CreateCommittedResource(&heap, D3D12_HEAP_FLAG_NONE, &desc, D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE,
			nullptr, IID_PPV_ARGS(&depth.Resource));
		depth.SRV = SUCCEEDED(hr) ? Create_Look_Depth_View(depth.Resource.Get()) : 0;
		if (!depth.SRV)
		{
			Log_Failure("CreateCommittedResource (look depth)", hr);
			LookFailed = true;
			return;
		}
	}
	Trail_Operation(&depth == &LookGround ? "copy of the ground depth" : "copy of the solid depth");
	D3D12_RESOURCE_BARRIER barriers[2];
	barriers[0] = Make_Transition(DepthBuffer.Get(), D3D12_RESOURCE_STATE_DEPTH_WRITE, D3D12_RESOURCE_STATE_COPY_SOURCE);
	barriers[1] = Make_Transition(depth.Resource.Get(), D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE, D3D12_RESOURCE_STATE_COPY_DEST);
	CommandList->ResourceBarrier(2, barriers);
	CommandList->CopyResource(depth.Resource.Get(), DepthBuffer.Get());
	barriers[0] = Make_Transition(DepthBuffer.Get(), D3D12_RESOURCE_STATE_COPY_SOURCE, D3D12_RESOURCE_STATE_DEPTH_WRITE);
	barriers[1] = Make_Transition(depth.Resource.Get(), D3D12_RESOURCE_STATE_COPY_DEST, D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE);
	CommandList->ResourceBarrier(2, barriers);
	DX12Device_Counters.Barriers += 4;
	depth.Ready = true;
}

void Release_Look_Resources()
{
	Release_Look_Targets();
	for (int i = 0; i < LOOK_PASSES; ++i)
	{
		LookPipelines[i].Reset();
	}
	LookRootSignature.Reset();
	LookFailed = false;
}

bool Prepare_Look_Target(LookTarget & target, unsigned width, unsigned height, DXGI_FORMAT format, bool drawn)
{
	if (target.Resource && target.Width == width && target.Height == height)
	{
		return true;
	}
	Release_Look_Target(target);

	D3D12_HEAP_PROPERTIES heap;
	memset(&heap, 0, sizeof(heap));
	heap.Type = D3D12_HEAP_TYPE_DEFAULT;
	D3D12_RESOURCE_DESC desc;
	memset(&desc, 0, sizeof(desc));
	desc.Dimension = D3D12_RESOURCE_DIMENSION_TEXTURE2D;
	desc.Width = width;
	desc.Height = height;
	desc.DepthOrArraySize = 1;
	desc.MipLevels = 1;
	desc.Format = format;
	desc.SampleDesc.Count = 1;
	desc.Flags = drawn ? D3D12_RESOURCE_FLAG_ALLOW_RENDER_TARGET : D3D12_RESOURCE_FLAG_NONE;
	HRESULT hr = D3D->CreateCommittedResource(&heap, D3D12_HEAP_FLAG_NONE, &desc, D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE,
		nullptr, IID_PPV_ARGS(&target.Resource));
	if (FAILED(hr))
	{
		Log_Failure("CreateCommittedResource (look)", hr);
		return false;
	}
	target.SRV = DX12Device::Allocate_SRV_Slot();
	target.RTV = drawn ? DX12Device::Allocate_RTV_Slot() : 0;
	if (!target.SRV || (drawn && !target.RTV))
	{
		return false;
	}
	D3D->CreateShaderResourceView(target.Resource.Get(), nullptr, SRV_CPU_Handle(target.SRV));
	SRVSlotResources[target.SRV] = target.Resource.Get();
	if (drawn)
	{
		D3D->CreateRenderTargetView(target.Resource.Get(), nullptr, RTV_Handle(target.RTV));
	}
	target.Width = width;
	target.Height = height;
	return true;
}

bool Prepare_Look_Resources(unsigned width, unsigned height)
{
	if (!LookPipelines[LOOK_PASS_FINAL] && !Create_Look_Pipelines())
	{
		return false;
	}
	const unsigned wide_height = 270;
	const unsigned wide_width = max(1u, width * wide_height / height);
	if (!Prepare_Look_Target(LookTargets[LOOK_SCENE], width, height, DXGI_FORMAT_B8G8R8A8_UNORM, false)
		|| !Prepare_Look_Target(LookTargets[LOOK_SHADE], (width + 1) / 2, (height + 1) / 2, DXGI_FORMAT_R16G16B16A16_FLOAT, true)
		|| !Prepare_Look_Target(LookTargets[LOOK_WIDE], wide_width, wide_height, DXGI_FORMAT_R16G16B16A16_FLOAT, true)
		|| !Prepare_Look_Target(LookTargets[LOOK_WIDE2], wide_width, wide_height, DXGI_FORMAT_R16G16B16A16_FLOAT, true))
	{
		return false;
	}
	if (!LookDepthSlot)
	{
		LookDepthSlot = Create_Look_Depth_View(DepthBuffer.Get());
		if (!LookDepthSlot)
		{
			return false;
		}
	}
	return true;
}

void Draw_Look_Pass(int pass, D3D12_CPU_DESCRIPTOR_HANDLE rtv, unsigned width, unsigned height, unsigned wide_slot, float * constants)
{
	static const char * const names[LOOK_PASSES] = { "new light: shading", "new light: small picture", "new light: blur", "new light: final" };
	Trail_Operation(names[pass]);
	CommandList->OMSetRenderTargets(1, &rtv, FALSE, nullptr);
	D3D12_VIEWPORT viewport = { 0.0f, 0.0f, (float)width, (float)height, 0.0f, 1.0f };
	D3D12_RECT scissor = { 0, 0, (LONG)width, (LONG)height };
	CommandList->RSSetViewports(1, &viewport);
	CommandList->RSSetScissorRects(1, &scissor);
	CommandList->SetPipelineState(LookPipelines[pass].Get());
	CommandList->SetGraphicsRootDescriptorTable(3, SRV_GPU_Handle(wide_slot));
	CommandList->SetGraphicsRoot32BitConstants(7, 20, constants, 0);
	CommandList->DrawInstanced(3, 1, 0, 0);
}

void Draw_Look(const DX12SceneLook & look)
{
	const bool ground = LookGround.Ready;
	const bool solid = LookSolid.Ready;
	LookGround.Ready = false;
	LookSolid.Ready = false;
	if (!Can_Draw_Look())
	{
		return;
	}
	ID3D12Resource * back_buffer = BackBuffers[BackBufferIndex].Get();
	if (!back_buffer)
	{
		return;
	}
	const D3D12_RESOURCE_DESC back_desc = back_buffer->GetDesc();
	const unsigned width = (unsigned)back_desc.Width;
	const unsigned height = back_desc.Height;
	if (back_desc.Format != DXGI_FORMAT_B8G8R8A8_UNORM || !Prepare_Look_Resources(width, height))
	{
		WWDEBUG_SAY(("DX12: the scene look could not be set up"));
		Debug_Log("frame %llu: the scene look could not be set up", DX12Device::Get_Frame_Number());
		LookFailed = true;
		return;
	}

	LookTarget & scene = LookTargets[LOOK_SCENE];
	LookTarget & shade = LookTargets[LOOK_SHADE];
	LookTarget & wide = LookTargets[LOOK_WIDE];
	LookTarget & wide2 = LookTargets[LOOK_WIDE2];

	const D3D12_RESOURCE_STATES read = D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE;
	const D3D12_RESOURCE_STATES draw = D3D12_RESOURCE_STATE_RENDER_TARGET;
	D3D12_RESOURCE_BARRIER barriers[4];
	Trail_Operation("new light: copy of the picture");
	barriers[0] = Make_Transition(back_buffer, draw, D3D12_RESOURCE_STATE_COPY_SOURCE);
	barriers[1] = Make_Transition(scene.Resource.Get(), read, D3D12_RESOURCE_STATE_COPY_DEST);
	CommandList->ResourceBarrier(2, barriers);
	CommandList->CopyResource(scene.Resource.Get(), back_buffer);
	barriers[0] = Make_Transition(back_buffer, D3D12_RESOURCE_STATE_COPY_SOURCE, draw);
	barriers[1] = Make_Transition(scene.Resource.Get(), D3D12_RESOURCE_STATE_COPY_DEST, read);
	barriers[2] = Make_Transition(DepthBuffer.Get(), D3D12_RESOURCE_STATE_DEPTH_WRITE, read);
	barriers[3] = Make_Transition(shade.Resource.Get(), read, draw);
	CommandList->ResourceBarrier(4, barriers);

	ID3D12DescriptorHeap * heaps[] = { SRVHeap.Get(), SamplerHeap.Get() };
	CommandList->SetDescriptorHeaps(2, heaps);
	CommandList->SetGraphicsRootSignature(LookRootSignature.Get());
	CommandList->SetGraphicsRootDescriptorTable(0, SRV_GPU_Handle(scene.SRV));
	CommandList->SetGraphicsRootDescriptorTable(1, SRV_GPU_Handle(LookDepthSlot));
	CommandList->SetGraphicsRootDescriptorTable(2, SRV_GPU_Handle(shade.SRV));
	// Without a picture of the ground everything counts as ground.
	CommandList->SetGraphicsRootDescriptorTable(4, SRV_GPU_Handle(ground ? LookGround.SRV : LookDepthSlot));
	CommandList->SetGraphicsRootDescriptorTable(5, SRV_GPU_Handle(solid ? LookSolid.SRV : LookDepthSlot));
	const bool fog = look.Fog && look.Fog->Get_SRV_Slot();
	if (fog)
	{
		Ensure_State(look.Fog, D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE);
	}
	CommandList->SetGraphicsRootDescriptorTable(6, SRV_GPU_Handle(fog ? look.Fog->Get_SRV_Slot() : scene.SRV));
	CommandList->IASetPrimitiveTopology(D3D_PRIMITIVE_TOPOLOGY_TRIANGLELIST);

	float constants[20] =
	{
		look.PlaneMinX, look.PlaneMaxY, look.PlaneMaxX, look.PlaneMinY,
		look.Near, look.Far, (float)width, (float)height,
		(float)shade.Width, (float)shade.Height, 0.0f, 0.0f
	};
	if (fog)
	{
		memcpy(&constants[12], look.FogU, sizeof(look.FogU));
		memcpy(&constants[16], look.FogV, sizeof(look.FogV));
	}
	float * step = &constants[10];

	Draw_Look_Pass(LOOK_PASS_SHADE, RTV_Handle(shade.RTV), shade.Width, shade.Height, wide.SRV, constants);

	barriers[0] = Make_Transition(shade.Resource.Get(), draw, read);
	barriers[1] = Make_Transition(wide.Resource.Get(), read, draw);
	CommandList->ResourceBarrier(2, barriers);
	step[0] = 0.25f / wide.Width;
	step[1] = 0.25f / wide.Height;
	Draw_Look_Pass(LOOK_PASS_WIDE, RTV_Handle(wide.RTV), wide.Width, wide.Height, wide2.SRV, constants);

	barriers[0] = Make_Transition(wide.Resource.Get(), draw, read);
	barriers[1] = Make_Transition(wide2.Resource.Get(), read, draw);
	CommandList->ResourceBarrier(2, barriers);
	step[0] = 1.0f / wide.Width;
	step[1] = 0.0f;
	Draw_Look_Pass(LOOK_PASS_BLUR, RTV_Handle(wide2.RTV), wide.Width, wide.Height, wide.SRV, constants);

	barriers[0] = Make_Transition(wide2.Resource.Get(), draw, read);
	barriers[1] = Make_Transition(wide.Resource.Get(), read, draw);
	CommandList->ResourceBarrier(2, barriers);
	step[0] = 0.0f;
	step[1] = 1.0f / wide.Height;
	Draw_Look_Pass(LOOK_PASS_BLUR, RTV_Handle(wide.RTV), wide.Width, wide.Height, wide2.SRV, constants);

	barriers[0] = Make_Transition(wide.Resource.Get(), draw, read);
	CommandList->ResourceBarrier(1, barriers);
	Draw_Look_Pass(LOOK_PASS_FINAL, RTV_Handle(BackBufferIndex), width, height, wide.SRV, constants);

	barriers[0] = Make_Transition(DepthBuffer.Get(), read, D3D12_RESOURCE_STATE_DEPTH_WRITE);
	CommandList->ResourceBarrier(1, barriers);
	DX12Device_Counters.Barriers += 14;

	// The interface is drawn next.
	Restore_Command_List_State();
}

bool Init_Device(HWND hwnd)
{
	Window = hwnd;
	MainThreadID = GetCurrentThreadId();

	if (!Load_Libraries())
	{
		return false;
	}

	// The debug layer has to be enabled before the device is created. It needs the Graphics Tools
	// optional Windows feature.
	bool debug_layer = DX12Device_DebugLayer;
#ifdef _DEBUG
	debug_layer = true;
#endif
	UINT factory_flags = 0;
	if (debug_layer)
	{
		// Very slow, so only when DX12GBV=1 is set in the environment.
		char gbv[8];
		const BOOL gpu_validation = GetEnvironmentVariableA("DX12GBV", gbv, sizeof(gbv)) == 1 && gbv[0] == '1';
		ComPtr<ID3D12Debug> debug;
		if (D3D12GetDebugInterfaceFunc && SUCCEEDED(D3D12GetDebugInterfaceFunc(IID_PPV_ARGS(&debug))))
		{
			debug->EnableDebugLayer();
			ComPtr<ID3D12Debug1> debug1;
			if (SUCCEEDED(debug.As(&debug1)))
			{
				debug1->SetEnableGPUBasedValidation(gpu_validation);
			}
			factory_flags = DXGI_CREATE_FACTORY_DEBUG;
			Debug_Log("debug layer enabled, GPU-based validation %s", gpu_validation ? "on" : "off");
		}
		else
		{
			Debug_Log("D3D12GetDebugInterface failed; the debug layer needs the Graphics Tools optional feature");
		}
	}

	HRESULT hr = CreateDXGIFactory2Func_(factory_flags, IID_PPV_ARGS(&Factory));
	if (FAILED(hr) && factory_flags != 0)
	{
		hr = CreateDXGIFactory2Func_(0, IID_PPV_ARGS(&Factory));
	}
	if (FAILED(hr))
	{
		Log_Failure("CreateDXGIFactory2", hr);
		return false;
	}

	if (!Select_Adapter())
	{
		WWDEBUG_SAY(("DX12: no hardware adapter supports Direct3D 12 at feature level 11_0"));
		return false;
	}
	WWDEBUG_SAY(("DX12: adapter %s (vendor 0x%04x, device 0x%04x, %u MB)", AdapterName,
		AdapterDesc.VendorId, AdapterDesc.DeviceId, (unsigned)(AdapterDesc.DedicatedVideoMemory / (1024 * 1024))));

	Debug_Log("adapter %s (vendor 0x%04x, device 0x%04x)", AdapterName, AdapterDesc.VendorId, AdapterDesc.DeviceId);

	Enable_Page_Fault_Report();
	hr = D3D12CreateDeviceFunc(Adapter.Get(), D3D_FEATURE_LEVEL_11_0, IID_PPV_ARGS(&D3D));
	if (FAILED(hr))
	{
		Log_Failure("D3D12CreateDevice", hr);
		return false;
	}
	LastFailureKind = DX12Device::FAILURE_LATER;
	if (TestFailInit == DX12Device::FAILURE_LATER)
	{
		Log_Failure("test", E_FAIL);
		return false;
	}

	// Messages are collected for dx12debug.log; nothing breaks into the debugger.
	if (DX12Device_DebugLayer && SUCCEEDED(D3D.As(&InfoQueue)))
	{
		InfoQueue->SetBreakOnSeverity(D3D12_MESSAGE_SEVERITY_CORRUPTION, FALSE);
		InfoQueue->SetBreakOnSeverity(D3D12_MESSAGE_SEVERITY_ERROR, FALSE);
		InfoQueue->SetBreakOnSeverity(D3D12_MESSAGE_SEVERITY_WARNING, FALSE);
		InfoQueue->SetMessageCountLimit(65536);
		// Render targets are cleared to whatever color the game asks for, so they have no optimized
		// clear value; the performance warning about that would fire on every clear.
		D3D12_MESSAGE_ID denied[] = {
			D3D12_MESSAGE_ID_CLEARRENDERTARGETVIEW_MISMATCHINGCLEARVALUE,
			D3D12_MESSAGE_ID_CLEARDEPTHSTENCILVIEW_MISMATCHINGCLEARVALUE,
		};
		D3D12_INFO_QUEUE_FILTER filter;
		memset(&filter, 0, sizeof(filter));
		filter.DenyList.NumIDs = (UINT)(sizeof(denied) / sizeof(denied[0]));
		filter.DenyList.pIDList = denied;
		InfoQueue->AddStorageFilterEntries(&filter);
		DebugMessagesDiscarded = InfoQueue->GetNumMessagesDiscardedByMessageCountLimit();
	}
	else if (DX12Device_DebugLayer)
	{
		Debug_Log("ID3D12InfoQueue is not available, debug layer messages are not logged");
	}

	Enumerate_Display_Modes();

	D3D12_COMMAND_QUEUE_DESC queue_desc;
	memset(&queue_desc, 0, sizeof(queue_desc));
	queue_desc.Type = D3D12_COMMAND_LIST_TYPE_DIRECT;
	queue_desc.Flags = D3D12_COMMAND_QUEUE_FLAG_NONE;
	hr = D3D->CreateCommandQueue(&queue_desc, IID_PPV_ARGS(&Queue));
	if (FAILED(hr))
	{
		Log_Failure("CreateCommandQueue", hr);
		return false;
	}

	hr = D3D->CreateFence(0, D3D12_FENCE_FLAG_NONE, IID_PPV_ARGS(&Fence));
	if (FAILED(hr))
	{
		Log_Failure("CreateFence", hr);
		return false;
	}
	NextFenceValue = 1;
	FenceEvent = CreateEvent(nullptr, FALSE, FALSE, nullptr);
	if (!FenceEvent)
	{
		WWDEBUG_SAY(("DX12: CreateEvent failed"));
		return false;
	}

	for (int i = 0; i < FRAME_COUNT; ++i)
	{
		hr = D3D->CreateCommandAllocator(D3D12_COMMAND_LIST_TYPE_DIRECT, IID_PPV_ARGS(&Frames[i].Allocator));
		if (FAILED(hr))
		{
			Log_Failure("CreateCommandAllocator", hr);
			return false;
		}
		Frames[i].FenceValue = 0;
		if (!Create_Frame_Page(FRAME_MEMORY_SIZE, Frames[i].Memory))
		{
			return false;
		}
	}
	FrameIndex = 0;
	FrameSlotPrepared = false;

	hr = D3D->CreateCommandList(0, D3D12_COMMAND_LIST_TYPE_DIRECT, Frames[0].Allocator.Get(), nullptr, IID_PPV_ARGS(&CommandList));
	if (FAILED(hr))
	{
		Log_Failure("CreateCommandList", hr);
		return false;
	}
	CommandList->Close();
	Recording = false;

	hr = D3D->CreateCommandAllocator(D3D12_COMMAND_LIST_TYPE_DIRECT, IID_PPV_ARGS(&UploadAllocator));
	if (FAILED(hr))
	{
		Log_Failure("CreateCommandAllocator (uploads)", hr);
		return false;
	}
	hr = D3D->CreateCommandList(0, D3D12_COMMAND_LIST_TYPE_DIRECT, UploadAllocator.Get(), nullptr, IID_PPV_ARGS(&UploadList));
	if (FAILED(hr))
	{
		Log_Failure("CreateCommandList (uploads)", hr);
		return false;
	}
	UploadList->Close();
	Create_Trail();

	RTVHeap = Create_Descriptor_Heap(D3D12_DESCRIPTOR_HEAP_TYPE_RTV, RTV_HEAP_SIZE, false);
	DSVHeap = Create_Descriptor_Heap(D3D12_DESCRIPTOR_HEAP_TYPE_DSV, DSV_HEAP_SIZE, false);
	SRVHeap = Create_Descriptor_Heap(D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV, SRV_HEAP_SIZE, true);
	SamplerHeap = Create_Descriptor_Heap(D3D12_DESCRIPTOR_HEAP_TYPE_SAMPLER, SAMPLER_HEAP_SIZE, true);
	if (!RTVHeap || !DSVHeap || !SRVHeap || !SamplerHeap)
	{
		return false;
	}
	RTVDescriptorSize = D3D->GetDescriptorHandleIncrementSize(D3D12_DESCRIPTOR_HEAP_TYPE_RTV);
	DSVDescriptorSize = D3D->GetDescriptorHandleIncrementSize(D3D12_DESCRIPTOR_HEAP_TYPE_DSV);
	SRVDescriptorSize = D3D->GetDescriptorHandleIncrementSize(D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV);
	SamplerDescriptorSize = D3D->GetDescriptorHandleIncrementSize(D3D12_DESCRIPTOR_HEAP_TYPE_SAMPLER);
	SRVHeapCPU = SRVHeap->GetCPUDescriptorHandleForHeapStart();
	SRVHeapGPU = SRVHeap->GetGPUDescriptorHandleForHeapStart();
	SamplerHeapCPU = SamplerHeap->GetCPUDescriptorHandleForHeapStart();
	SamplerHeapGPU = SamplerHeap->GetGPUDescriptorHandleForHeapStart();

	SRVSlotResources.assign(SRV_HEAP_SIZE, nullptr);
	{
		std::lock_guard<std::mutex> lock(ResourceMutex);
		NextSRVSlot = 1;
		FreeSRVSlots.clear();
		DeferredSRVFrees.clear();
		NextRTVSlot = BACK_BUFFER_COUNT;
		FreeRTVSlots.clear();
		NextDSVSlot = 1;
		FreeDSVSlots.clear();
	}

	if (!Create_Root_Signature())
	{
		return false;
	}

	if (!Create_White_Texture())
	{
		return false;
	}

	DefaultSampler = Get_Sampler(2, 2, 0, 1, 1, 1, 0);

	// Direct3D 11 class hardware reads B8G8R8A8 vertex colors, but check rather than fail later.
	D3D12_FEATURE_DATA_FORMAT_SUPPORT format_support;
	memset(&format_support, 0, sizeof(format_support));
	format_support.Format = DXGI_FORMAT_B8G8R8A8_UNORM;
	ColorVertexFormatSupported = SUCCEEDED(D3D->CheckFeatureSupport(D3D12_FEATURE_FORMAT_SUPPORT, &format_support, sizeof(format_support)))
		&& (format_support.Support1 & D3D12_FORMAT_SUPPORT1_IA_VERTEX_BUFFER) != 0;
	if (!ColorVertexFormatSupported)
	{
		WWDEBUG_SAY(("DX12: B8G8R8A8 vertex colors are not supported; game vertex shaders with D3DCOLOR inputs are unavailable"));
		Debug_Log("B8G8R8A8_UNORM is not a vertex format here; game vertex shaders with D3DVSDT_D3DCOLOR inputs fail");
	}

	memset(&CurrentViewport, 0, sizeof(CurrentViewport));
	memset(&CurrentScissor, 0, sizeof(CurrentScissor));
	HasPresented = false;
	return true;
}

// Releases every object owned by this file. The GPU must be idle.
void Release_All()
{
	// With the device pointer already cleared, the target textures release their resources at once.
	Release_Targets();

	// Dirty levels that were never uploaded are lost with the device, as all GPU contents are.
	std::vector<DX12TextureClass *> dirty;
	dirty.swap(DirtyTextures);
	for (size_t i = 0; i < dirty.size(); ++i)
	{
		dirty[i]->Release_Ref();
	}

	std::vector<PendingUpload> uploads;
	std::vector<DeferredRelease> releases;
	{
		std::lock_guard<std::mutex> lock(ResourceMutex);
		uploads.swap(PendingUploads);
		releases.swap(DeferredReleases);
		for (std::map<UINT64, std::vector<PooledResource> >::iterator it = ResourcePool.begin(); it != ResourcePool.end(); ++it)
		{
			for (size_t i = 0; i < it->second.size(); ++i)
			{
				DeferredRelease idle = { 0, it->second[i].Resource, 0, 0, 0 };
				releases.push_back(idle);
			}
		}
		ResourcePool.clear();
		ResourcePoolBytes = 0;
		DeferredSRVFrees.clear();
		FreeSRVSlots.clear();
		NextSRVSlot = 1;
		FreeRTVSlots.clear();
		NextRTVSlot = BACK_BUFFER_COUNT;
		FreeDSVSlots.clear();
		NextDSVSlot = 1;
		PendingUploadBytes = 0;
		HasPendingUploads = false;
	}
	for (size_t i = 0; i < uploads.size(); ++i)
	{
		if (uploads[i].Upload)
			uploads[i].Upload->Release();
		if (uploads[i].Texture)
			uploads[i].Texture->Release_Ref();
	}
	for (size_t i = 0; i < releases.size(); ++i)
	{
		releases[i].Resource->Release();
	}

	PipelineStates.clear();
	VertexShaders.clear();
	PixelShaders.clear();
	NextShaderId = 1;
	LastVertexShader = nullptr;
	LastPixelShader = nullptr;
	GameShaderCaches.clear();
	GameLayouts.clear();
	DX12GameShaders_Clear();
	RootSignature.Reset();
	SamplerCache.clear();
	for (unsigned stage = 0; stage < DX12_MAX_STAGES; ++stage)
	{
		StageSamplers[stage].Valid = false;
	}
	WhiteTexture.Reset();
	Release_Gamma_Resources();
	Release_Look_Resources();
	SRVSlotResources.clear();

	for (int i = 0; i < BACK_BUFFER_COUNT; ++i)
	{
		BackBuffers[i].Reset();
	}
	DepthBuffer.Reset();
	SwapChain.Reset();

	for (int i = 0; i < FRAME_COUNT; ++i)
	{
		Frames[i].Allocator.Reset();
		Frames[i].FenceValue = 0;
		Frames[i].Memory = FramePage();
		Frames[i].Extra.clear();
	}
	FrameIndex = 0;
	FrameSlotPrepared = false;
	FrameHasRenderTarget = false;
	HasPresented = false;
	Recording = false;
	Release_Trail();
	CommandList.Reset();
	UploadList.Reset();
	UploadAllocator.Reset();

	RTVHeap.Reset();
	DSVHeap.Reset();
	SRVHeap.Reset();
	SamplerHeap.Reset();
	GPUTimeHeap.Reset();
	GPUTimeResults.Reset();
	memset(GPUTimeFrames, 0, sizeof(GPUTimeFrames));

	Queue.Reset();
	Fence.Reset();
	if (FenceEvent)
	{
		CloseHandle(FenceEvent);
		FenceEvent = nullptr;
	}
	NextFenceValue = 1;

	Flush_Debug_Messages();
	InfoQueue.Reset();
	D3D.Reset();
	Adapter.Reset();
	Factory.Reset();
	DisplayModes.clear();

	BoundPipelineState = nullptr;
	BoundTopology = D3D_PRIMITIVE_TOPOLOGY_UNDEFINED;
	BoundStencilRef = NO_STENCIL_REF;
	LastVSConstantsGPU = 0;
	LastPSConstantsGPU = 0;
	LastGameVSConstantsGPU = 0;
	LastGamePSConstantsGPU = 0;
	Invalidate_Draw_Bindings();
}

bool Create_Depth_Buffer(unsigned width, unsigned height)
{
	D3D12_HEAP_PROPERTIES heap;
	memset(&heap, 0, sizeof(heap));
	heap.Type = D3D12_HEAP_TYPE_DEFAULT;

	D3D12_RESOURCE_DESC desc;
	memset(&desc, 0, sizeof(desc));
	desc.Dimension = D3D12_RESOURCE_DIMENSION_TEXTURE2D;
	desc.Width = width;
	desc.Height = height;
	desc.DepthOrArraySize = 1;
	desc.MipLevels = 1;
	desc.Format = DXGI_FORMAT_R24G8_TYPELESS;	// the scene look reads the depth in a shader
	desc.SampleDesc.Count = 1;
	desc.Layout = D3D12_TEXTURE_LAYOUT_UNKNOWN;
	desc.Flags = D3D12_RESOURCE_FLAG_ALLOW_DEPTH_STENCIL;

	D3D12_CLEAR_VALUE clear;
	memset(&clear, 0, sizeof(clear));
	clear.Format = DXGI_FORMAT_D24_UNORM_S8_UINT;
	clear.DepthStencil.Depth = 1.0f;
	clear.DepthStencil.Stencil = 0;

	HRESULT hr = D3D->CreateCommittedResource(&heap, D3D12_HEAP_FLAG_NONE, &desc, D3D12_RESOURCE_STATE_DEPTH_WRITE, &clear, IID_PPV_ARGS(&DepthBuffer));
	if (FAILED(hr))
	{
		Log_Failure("CreateCommittedResource (depth buffer)", hr);
		return false;
	}

	D3D12_DEPTH_STENCIL_VIEW_DESC view;
	memset(&view, 0, sizeof(view));
	view.Format = DXGI_FORMAT_D24_UNORM_S8_UINT;
	view.ViewDimension = D3D12_DSV_DIMENSION_TEXTURE2D;
	D3D->CreateDepthStencilView(DepthBuffer.Get(), &view, DSV_Handle(0));
	return true;
}

bool Has_Render_Target()
{
	return SwapChain && BackBuffers[BackBufferIndex] && DepthBuffer;
}

} // namespace

unsigned long long DX12Device_Query_Ticks()
{
	return Query_Ticks();
}

bool DX12Device_Time_Sections = false;

bool DX12Device_Is_Main_Thread()
{
	return MainThreadID != 0 && Is_Main_Thread();
}

void DX12Device_Set_User_Data_Directory(const char * directory)
{
	UserDataDirectory[0] = '\0';
	if (directory == nullptr || directory[0] == '\0')
	{
		return;
	}
	snprintf(UserDataDirectory, sizeof(UserDataDirectory), "%s", directory);
	const size_t length = strlen(UserDataDirectory);
	const char last = UserDataDirectory[length - 1];
	if (last != '\\' && last != '/' && length + 1 < sizeof(UserDataDirectory))
	{
		UserDataDirectory[length] = '\\';
		UserDataDirectory[length + 1] = '\0';
	}
}

void DX12Device_Set_Debug_Log_Directory(const char * directory)
{
	std::lock_guard<std::mutex> lock(DebugLogMutex);
	snprintf(DebugLogDirectory, sizeof(DebugLogDirectory), "%s", directory ? directory : "");
}

// TheSuperHackers @feature One line about the device for the record of a fatal error: removed or not, the first failure,
// the frame and the video memory in use. Called from the crash handler, so it takes no lock and allocates nothing.
const char * DX12Device_Get_Crash_Status()
{
	static char status[300];
	if (!D3D)
	{
		snprintf(status, sizeof(status), "Direct3D 12 not running%s%s", FailureReason[0] ? ", first failure: " : "", FailureReason);
		return status;
	}
	const HRESULT removed = D3D->GetDeviceRemovedReason();
	char memory[96] = "";
	ComPtr<IDXGIAdapter3> adapter3;
	if (Adapter && SUCCEEDED(Adapter.As(&adapter3)))
	{
		DXGI_QUERY_VIDEO_MEMORY_INFO info;
		if (SUCCEEDED(adapter3->QueryVideoMemoryInfo(0, DXGI_MEMORY_SEGMENT_GROUP_LOCAL, &info)))
			snprintf(memory, sizeof(memory), ", video memory %llu of %llu MB", (unsigned long long)(info.CurrentUsage >> 20), (unsigned long long)(info.Budget >> 20));
	}
	snprintf(status, sizeof(status), "Direct3D 12 frame %llu, %s (0x%08x)%s%s%s", DX12Device::Get_Frame_Number(),
		removed == S_OK ? "device ok" : "device removed", (unsigned)removed, memory,
		FailureReason[0] ? ", first failure: " : "", FailureReason);
	return status;
}

// For the record of a fatal error, like DX12Device_Get_Crash_Status: what the card was doing when it was lost, in one line, and the page
// fault. Empty while the device works, never empty when it was lost.
const char * DX12Device_Get_Crash_Trail()
{
	static char trail[2600];
	trail[0] = '\0';
	if (D3D && D3D->GetDeviceRemovedReason() != S_OK)
	{
		if (!DX12Device_Trail_On)
		{
			return "not recorded this time, the next start records it";
		}
		Describe_Page_Fault(trail, 500);
		const size_t used = strlen(trail);
		snprintf(trail + used, sizeof(trail) - used, "%s", used != 0 ? "; " : "");
		Describe_Trail(trail + strlen(trail), sizeof(trail) - strlen(trail));
	}
	return trail;
}

void DX12Device_Get_Video_Memory(unsigned long long & usage, unsigned long long & budget)
{
	usage = 0;
	budget = 0;
	ComPtr<IDXGIAdapter3> adapter3;
	if (D3D && Adapter && SUCCEEDED(Adapter.As(&adapter3)))
	{
		DXGI_QUERY_VIDEO_MEMORY_INFO info;
		if (SUCCEEDED(adapter3->QueryVideoMemoryInfo(0, DXGI_MEMORY_SEGMENT_GROUP_LOCAL, &info)))
		{
			usage = info.CurrentUsage;
			budget = info.Budget;
		}
	}
}

// Used by DX12TextureClass. Descriptor writes are free threaded, so this may run on the loader
// thread; the slot is not visible to the main thread until the texture is handed over. Bind_Texture
// later rewrites an equivalent default view once on first use.
void DX12Device_Write_SRV(unsigned slot, ID3D12Resource * resource, unsigned dxgi_format, unsigned mip_levels, unsigned component_mapping)
{
	if (!D3D || !SRVHeap || !resource || slot == 0 || slot >= SRV_HEAP_SIZE)
	{
		return;
	}
	D3D12_SHADER_RESOURCE_VIEW_DESC desc = {};
	desc.Format = (DXGI_FORMAT)dxgi_format;
	desc.ViewDimension = D3D12_SRV_DIMENSION_TEXTURE2D;
	desc.Shader4ComponentMapping = component_mapping;
	desc.Texture2D.MostDetailedMip = 0;
	desc.Texture2D.MipLevels = mip_levels ? mip_levels : (UINT)-1;
	desc.Texture2D.PlaneSlice = 0;
	desc.Texture2D.ResourceMinLODClamp = 0.0f;
	D3D->CreateShaderResourceView(resource, &desc, SRV_CPU_Handle(slot));
}

// Used by DX12TextureClass for render targets, which are always B8G8R8A8. Main thread only.
void DX12Device_Write_RTV(unsigned slot, ID3D12Resource * resource)
{
	if (!D3D || !RTVHeap || !resource || slot < BACK_BUFFER_COUNT || slot >= RTV_HEAP_SIZE)
	{
		return;
	}
	D3D12_RENDER_TARGET_VIEW_DESC desc = {};
	desc.Format = DXGI_FORMAT_B8G8R8A8_UNORM;
	desc.ViewDimension = D3D12_RTV_DIMENSION_TEXTURE2D;
	desc.Texture2D.MipSlice = 0;
	desc.Texture2D.PlaneSlice = 0;
	D3D->CreateRenderTargetView(resource, &desc, RTV_Handle(slot));
}

// Used by DX12TextureClass for depth targets, which are R24G8_TYPELESS. Main thread only.
void DX12Device_Write_DSV(unsigned slot, ID3D12Resource * resource)
{
	if (!D3D || !DSVHeap || !resource || slot == 0 || slot >= DSV_HEAP_SIZE)
	{
		return;
	}
	D3D12_DEPTH_STENCIL_VIEW_DESC desc = {};
	desc.Format = DXGI_FORMAT_D24_UNORM_S8_UINT;
	desc.ViewDimension = D3D12_DSV_DIMENSION_TEXTURE2D;
	desc.Flags = D3D12_DSV_FLAG_NONE;
	desc.Texture2D.MipSlice = 0;
	D3D->CreateDepthStencilView(resource, &desc, DSV_Handle(slot));
}

// -dx12debug: runs a small game shader pair through the registry (registration, creation with a
// vertex declaration, a pixel shader variant) and creates pipeline states for every pairing with the
// generated shaders, which checks that their signatures match.
static void Run_Game_Shader_Self_Test()
{
	static const char vs_source[] =
		"struct GameVSInput\n"
		"{\n"
		"\tfloat3 Position : V0;\n"
		"\tfloat4 Diffuse : V1;\n"
		"\tfloat2 Tex : V2;\n"
		"};\n"
		"\n"
		"GameVSOutput SelfTestVS(GameVSInput input)\n"
		"{\n"
		"\tGameVSOutput output = (GameVSOutput)0;\n"
		"\tfloat4 position = float4(input.Position, 1.0);\n"
		"\toutput.Position = float4(dot(position, c[4]), dot(position, c[5]), dot(position, c[6]), dot(position, c[7]));\n"
		"\toutput.Diffuse = input.Diffuse;\n"
		"\toutput.Tex0 = float4(input.Tex, 0.0, 1.0);\n"
		"\toutput.Fog = 1.0;\n"
		"\treturn output;\n"
		"}\n";
	static const char ps_source[] =
		"float4 SelfTestPS(GamePSInput input)\n"
		"{\n"
		"\tfloat4 t0 = Texture0.Sample(Sampler0, input.Tex0.xy);\n"
		"\tfloat4 r0 = input.Diffuse * t0;\n"
		"\tr0.rgb = saturate(r0.rgb * c[0].rgb * 2.0);\n"
		"\treturn r0;\n"
		"}\n";
	// D3DVSD_STREAM(0), D3DVSD_REG(0, D3DVSDT_FLOAT3), D3DVSD_REG(1, D3DVSDT_D3DCOLOR),
	// D3DVSD_REG(2, D3DVSDT_FLOAT2), D3DVSD_END()
	static const unsigned declaration[] = { 0x20000000, 0x40020000, 0x40040001, 0x40010002, 0xffffffff };
	const unsigned fvf = FVF_XYZ | FVF_DIFFUSE | (1 << FVF_TEXCOUNT_SHIFT);

	DX12Device::Register_Game_Shader("dx12_selftest_vs", true, vs_source, "SelfTestVS");
	DX12Device::Register_Game_Shader("dx12_selftest_ps", false, ps_source, "SelfTestPS");

	const unsigned vs = DX12Device::Create_Game_Shader("dx12_selftest_vs", true, declaration);
	const unsigned ps = DX12Device::Create_Game_Shader("DX12_SelfTest_PS", false, nullptr);	// names compare without case
	const unsigned missing = DX12Device::Create_Game_Shader("dx12_selftest_missing_ps", false, nullptr);
	bool ok = vs != 0 && (vs & 1) != 0 && ps != 0 && (ps & 1) == 0 && missing == 0
		&& DX12Device::Is_Game_Shader(vs, true) && DX12Device::Is_Game_Shader(ps, false) && !DX12Device::Is_Game_Shader(vs, false);
	const char * failed = ok ? nullptr : "registration or creation";

	int vs_index = -1;
	int ps_index = -1;
	unsigned layout_id = 0;
	if (ok)
	{
		DX12GameShaders_Resolve_Handle(vs, true, &vs_index, &layout_id);
		DX12GameShaders_Resolve_Handle(ps, false, &ps_index, nullptr);

		DX12GamePSVariant variant;
		memset(&variant, 0, sizeof(variant));
		variant.Projected[1] = 3;
		variant.AlphaFunc = 7;		// D3DCMP_GREATEREQUAL
		variant.Fog = 1;
		const ShaderEntry & game_vs = Get_Game_Shader(vs_index, nullptr);
		const ShaderEntry & game_ps = Get_Game_Shader(ps_index, &variant);

		// Generated shaders for one modulated texture with fog.
		DX12VSKey vs_key;
		memset(&vs_key, 0, sizeof(vs_key));
		vs_key.FVF = fvf;
		for (unsigned stage = 0; stage < DX12_MAX_STAGES; ++stage)
		{
			vs_key.TexCoordSet[stage] = 0xff;
		}
		vs_key.TexCoordSet[0] = 0;
		vs_key.Fog = FFP_VS_FOG_LINEAR;
		DX12PSKey ps_key;
		memset(&ps_key, 0, sizeof(ps_key));
		ps_key.Stages[0].ColorOp = 4;		// D3DTOP_MODULATE
		ps_key.Stages[0].ColorArg1 = 2;		// D3DTA_TEXTURE
		ps_key.Stages[0].ColorArg2 = 0;		// D3DTA_DIFFUSE
		ps_key.Stages[0].AlphaOp = 2;		// D3DTOP_SELECTARG1
		ps_key.Stages[0].AlphaArg1 = 2;
		ps_key.Stages[0].Texture = FFP_TEXTURE_SAMPLED;
		ps_key.Fog = 1;
		const ShaderEntry & ffp_vs = Get_Vertex_Shader(vs_key);
		const ShaderEntry & ffp_ps = Get_Pixel_Shader(ps_key);
		FVFLayout ffp_layout;
		ok = game_vs.Code && game_ps.Code && ffp_vs.Code && ffp_ps.Code && Decode_FVF(fvf, ffp_layout)
			&& layout_id >= 1 && layout_id <= GameLayouts.size();
		failed = ok ? nullptr : "compile";

		if (ok)
		{
			PSOKey key;
			memset(&key, 0, sizeof(key));
			key.TopologyType = D3D12_PRIMITIVE_TOPOLOGY_TYPE_TRIANGLE;
			key.ColorWriteMask = 0xf;
			key.ZEnable = 1;
			key.ZWriteEnable = 1;
			key.ZFunc = 4;				// D3DCMP_LESSEQUAL
			key.CullMode = 1;			// D3DCULL_NONE
			key.FillMode = 3;			// D3DFILL_SOLID
			key.RTVFormat = DXGI_FORMAT_B8G8R8A8_UNORM;
			key.DSVFormat = DXGI_FORMAT_D24_UNORM_S8_UINT;

			const FVFLayout & game_layout = GameLayouts[layout_id - 1].Layout;
			key.VertexShader = game_vs.Id;
			key.PixelShader = game_ps.Id;
			key.InputLayout = layout_id;
			ok = Get_Pipeline_State(key, game_layout, game_vs.Code.Get(), game_ps.Code.Get()) != nullptr;
			key.PixelShader = ffp_ps.Id;
			ok = ok && Get_Pipeline_State(key, game_layout, game_vs.Code.Get(), ffp_ps.Code.Get()) != nullptr;
			key.VertexShader = ffp_vs.Id;
			key.PixelShader = game_ps.Id;
			key.InputLayout = 0;
			key.FVF = fvf;
			ok = ok && Get_Pipeline_State(key, ffp_layout, ffp_vs.Code.Get(), game_ps.Code.Get()) != nullptr;
			failed = ok ? nullptr : "pipeline state";
		}
	}

	DX12Device::Delete_Game_Shader(vs);
	DX12Device::Delete_Game_Shader(ps);
	if (ok && (DX12Device::Is_Game_Shader(vs, true) || DX12Device::Is_Game_Shader(ps, false)))
	{
		ok = false;
		failed = "delete";
	}

	if (ok)
	{
		Debug_Log("game shader self test passed");
	}
	else
	{
		WWDEBUG_SAY(("DX12: game shader self test failed (%s)", failed));
		Debug_Log("game shader self test FAILED (%s)", failed);
	}
}

bool DX12Device::Init(void * hwnd)
{
	if (Device)
	{
		return true;
	}
	FailureReason[0] = '\0';
	LastFailureKind = FAILURE_LATER;
	if (!hwnd)
	{
		Set_Failure_Reason("there is no game window");
		WWDEBUG_SAY(("DX12: Init needs a window"));
		return false;
	}

	WWDEBUG_SAY(("DX12: initializing Direct3D 12"));
	DX12Device_Time_Sections = DX12Device_Stats || DX12Device_DebugLayer;
	if (DX12Device_DebugLayer)
	{
		Open_Debug_Log();
		Debug_Log("initializing Direct3D 12");
	}
	LastFailureKind = FAILURE_NO_DEVICE;
	if (!Init_Device((HWND)hwnd))
	{
		WWDEBUG_SAY(("DX12: initialization failed"));
		Debug_Log("initialization failed");
		if (Queue && Fence && FenceEvent)
		{
			Wait_For_Fence(Signal_Queue());
		}
		Release_All();
		Close_Debug_Log();
		return false;
	}
	Flush_Debug_Messages();
	if (DX12Device_Stats)
	{
		Open_Stats_Log();
	}

	Device = D3D.Get();
	Width = 0;
	Height = 0;

	// The registry is filled once per device, before the game creates any shader.
	DX12_Register_Game_Shaders();
	if (DX12Device_DebugLayer)
	{
#if DX12_GAME_SHADERS_ENABLED
		Run_Game_Shader_Self_Test();
#endif
		const int count = DX12GameShaders_Get_Count();
		Debug_Log("%d game shaders registered%s", count, DX12_GAME_SHADERS_ENABLED ? "" : " (game shaders are disabled)");
		for (int i = 0; i < count; ++i)
		{
			Debug_Log("  %s (%s)", DX12GameShaders_Get_Name(i), DX12GameShaders_Is_Vertex_Shader(i) ? "vertex" : "pixel");
		}
		Flush_Debug_Messages();
	}
	return true;
}

void DX12Device::Shutdown()
{
	if (!D3D)
	{
		Device = nullptr;
		return;
	}

	if (Recording)
	{
		Submit_Frame(false);
	}
	Execute_Uploads_Now();
	Wait_For_Fence(Signal_Queue());

	// The counters of the frames since the last heartbeat, and of the frame that was not presented.
	Fold_Frame_Counters();
	Write_Counters("shutdown at frame", FrameNumber);
	{
		std::lock_guard<std::mutex> lock(ShaderCacheMutex);
		Debug_Log("shader cache %s: packed=%u hits=%llu misses=%llu stores=%llu bytes_read=%llu bytes_written=%llu (%s)",
			Shader_Cache_Enabled() ? "on" : "off", ShaderPackHits.load(), ShaderCacheHitsTotal, ShaderCacheMissesTotal, ShaderCacheStoresTotal,
			ShaderCacheBytesRead, ShaderCacheBytesWritten, CompilerIdentity.c_str());
	}

	// Resources released from here on are released immediately.
	Device = nullptr;
	Release_All();
	Close_Debug_Log();
	Close_Stats_Log();
	Width = 0;
	Height = 0;
}

const char * DX12Device::Get_Failure_Reason()
{
	return FailureReason;
}

DX12Device::FailureKind DX12Device::Get_Failure_Kind()
{
	return LastFailureKind;
}

void DX12Device::Test_Fail_Init(FailureKind kind)
{
	TestFailInit = kind;
}

void DX12Device::Test_Refuse_Adapter(int index)
{
	TestRefuseAdapter = index;
}

const std::vector<DX12Device::ListedAdapter> & DX12Device::Get_Listed_Adapters()
{
	return ListedAdapters;
}

bool DX12Device::Is_Removed()
{
	return D3D && D3D->GetDeviceRemovedReason() != S_OK;
}

long DX12Device::Get_Removed_Reason()
{
	return D3D ? D3D->GetDeviceRemovedReason() : S_OK;
}

void DX12Device::Set_Start_Lost_Handler(void (*handler)())
{
	StartLostHandler = handler;
}

void DX12Device::Check_Start_Lost()
{
	// A failure on another thread waits for the next one here.
	if (StartLostHandler == nullptr || !Is_Main_Thread() || !Is_Removed())
	{
		return;
	}
	void (*handler)() = StartLostHandler;
	StartLostHandler = nullptr;
	handler();
}

void DX12Device::Report_Failure(const char * what, long result)
{
	if (StartLostHandler != nullptr && Is_Removed())
	{
		Log_Failure(what, result);
	}
}

void DX12Device::Finish_First_Frame()
{
	if (Fence)
	{
		// A few milliseconds. Windows ends a hanging graphics card after 2 seconds, and then the fence is reached as well.
		const UINT64 value = NextFenceValue - 1;
		const ULONGLONG end = GetTickCount64() + 10000;
		while (Fence->GetCompletedValue() < value && GetTickCount64() < end && SUCCEEDED(Fence->SetEventOnCompletion(value, FenceEvent)))
		{
			WaitForSingleObject(FenceEvent, 1000);
		}
	}
	if (Is_Removed())
	{
		Set_Failure_Reason("the first picture was not finished");
	}
	Check_Start_Lost();
}

void DX12Device::Get_Driver_Version(char * text, size_t size)
{
	LARGE_INTEGER version;
	if (Adapter && SUCCEEDED(Adapter->CheckInterfaceSupport(__uuidof(IDXGIDevice), &version)))
	{
		snprintf(text, size, "%u.%u.%u.%u", (unsigned)HIWORD(version.HighPart), (unsigned)LOWORD(version.HighPart),
			(unsigned)HIWORD(version.LowPart), (unsigned)LOWORD(version.LowPart));
	}
	else
	{
		snprintf(text, size, "unknown");
	}
}

void DX12Device::Test_Remove_Device()
{
	ComPtr<ID3D12Device5> device5;
	if (D3D && SUCCEEDED(D3D.As(&device5)))
	{
		device5->RemoveDevice();
	}
}

void DX12Device::Get_Adapter_Id(unsigned & vendor, unsigned & device)
{
	vendor = AdapterName[0] != '\0' ? AdapterDesc.VendorId : 0;
	device = AdapterName[0] != '\0' ? AdapterDesc.DeviceId : 0;
}

const char * DX12Device::Get_Adapter_Name()
{
	return AdapterName;
}

unsigned DX12Device::Get_Vendor_Id()
{
	return AdapterDesc.VendorId;
}

unsigned DX12Device::Get_Device_Id()
{
	return AdapterDesc.DeviceId;
}

unsigned long long DX12Device::Get_Dedicated_Video_Memory()
{
	return AdapterDesc.DedicatedVideoMemory;
}

int DX12Device::Get_Display_Mode_Count()
{
	return (int)DisplayModes.size();
}

DX12Device::DisplayMode DX12Device::Get_Display_Mode(int index)
{
	if (index < 0 || index >= (int)DisplayModes.size())
	{
		DisplayMode none = { 0, 0 };
		return none;
	}
	return DisplayModes[index];
}

bool DX12Device::Set_Resolution(unsigned width, unsigned height)
{
	if (!Device || width == 0 || height == 0)
	{
		return false;
	}
	if (Has_Render_Target() && width == Width && height == Height)
	{
		return true;
	}

	// Every reference to the back buffers has to be gone before ResizeBuffers.
	if (Recording)
	{
		Submit_Frame(false);
	}
	Wait_For_Fence(Signal_Queue());
	Process_Deferred();

	for (int i = 0; i < BACK_BUFFER_COUNT; ++i)
	{
		BackBuffers[i].Reset();
	}
	Release_Look_Targets();
	DepthBuffer.Reset();

	HRESULT hr;
	if (!SwapChain)
	{
		DXGI_SWAP_CHAIN_DESC1 desc;
		memset(&desc, 0, sizeof(desc));
		desc.Width = width;
		desc.Height = height;
		desc.Format = DXGI_FORMAT_B8G8R8A8_UNORM;
		desc.Stereo = FALSE;
		desc.SampleDesc.Count = 1;
		desc.SampleDesc.Quality = 0;
		desc.BufferUsage = DXGI_USAGE_RENDER_TARGET_OUTPUT;
		desc.BufferCount = BACK_BUFFER_COUNT;
		desc.Scaling = DXGI_SCALING_STRETCH;
		// Sequential, not discard: the presented back buffer keeps its contents, which Read_Back_Buffer
		// reads between frames (screenshots).
		desc.SwapEffect = DXGI_SWAP_EFFECT_FLIP_SEQUENTIAL;
		desc.AlphaMode = DXGI_ALPHA_MODE_UNSPECIFIED;
		desc.Flags = 0;

		ComPtr<IDXGISwapChain1> swap_chain;
		hr = Factory->CreateSwapChainForHwnd(Queue.Get(), Window, &desc, nullptr, nullptr, &swap_chain);
		if (FAILED(hr))
		{
			Log_Failure("CreateSwapChainForHwnd", hr);
			return false;
		}
		hr = swap_chain.As(&SwapChain);
		if (FAILED(hr))
		{
			Log_Failure("QueryInterface (IDXGISwapChain3)", hr);
			return false;
		}

		// Fullscreen is a borderless window managed by the game, never DXGI exclusive mode.
		Factory->MakeWindowAssociation(Window, DXGI_MWA_NO_ALT_ENTER);
	}
	else
	{
		hr = SwapChain->ResizeBuffers(BACK_BUFFER_COUNT, width, height, DXGI_FORMAT_B8G8R8A8_UNORM, 0);
		if (FAILED(hr))
		{
			Log_Failure("ResizeBuffers", hr);
			return false;
		}
	}

	D3D12_CPU_DESCRIPTOR_HANDLE rtv = RTVHeap->GetCPUDescriptorHandleForHeapStart();
	for (int i = 0; i < BACK_BUFFER_COUNT; ++i)
	{
		hr = SwapChain->GetBuffer(i, IID_PPV_ARGS(&BackBuffers[i]));
		if (FAILED(hr))
		{
			Log_Failure("GetBuffer", hr);
			for (int j = 0; j < BACK_BUFFER_COUNT; ++j)
			{
				BackBuffers[j].Reset();
			}
			return false;
		}
		D3D->CreateRenderTargetView(BackBuffers[i].Get(), nullptr, rtv);
		rtv.ptr += RTVDescriptorSize;
	}

	if (!Create_Depth_Buffer(width, height))
	{
		return false;
	}

	BackBufferIndex = SwapChain->GetCurrentBackBufferIndex();
	HasPresented = false;
	Width = width;
	Height = height;
	Set_Full_Viewport();

	WWDEBUG_SAY(("DX12: swap chain %ux%u", width, height));
	return true;
}

void DX12Device::Begin_Frame()
{
	if (!Device || Recording)
	{
		return;
	}

	Prepare_Frame_Slot();

	FrameSlot & frame = Frames[FrameIndex];
	HRESULT hr = frame.Allocator->Reset();
	if (FAILED(hr))
	{
		Log_Failure("CommandAllocator::Reset", hr);
		return;
	}
	hr = CommandList->Reset(frame.Allocator.Get(), nullptr);
	if (FAILED(hr))
	{
		Log_Failure("CommandList::Reset", hr);
		return;
	}
	Recording = true;
	Trail_Begin_Frame();
	Prepare_GPU_Times();
	Mark_GPU_Time("ground");

	if (SwapChain)
	{
		BackBufferIndex = SwapChain->GetCurrentBackBufferIndex();
	}
	FrameHasRenderTarget = Has_Render_Target();
	if (FrameHasRenderTarget)
	{
		Transition(CommandList.Get(), BackBuffers[BackBufferIndex].Get(), D3D12_RESOURCE_STATE_PRESENT, D3D12_RESOURCE_STATE_RENDER_TARGET);
	}

	// Binds the selected targets and keeps the viewport, which Direct3D 8 also keeps across frames.
	Restore_Command_List_State();
	Record_Uploads(CommandList.Get());
}

void DX12Device::End_Frame(bool present)
{
	if (!Device)
	{
		return;
	}

	if (Recording && !present && ++FrameEndsWithoutPresent < MAX_FRAME_ENDS_WITHOUT_PRESENT)
	{
		// Direct3D 8 EndScene without Present costs nothing; ending the command list here would take
		// a frame slot per render to texture pass and make the next frame wait for the GPU.
		return;
	}
	Submit_Frame(present);
}

void DX12Device::Submit_Frame(bool present)
{
	if (!Device)
	{
		return;
	}
	FrameEndsWithoutPresent = 0;
	const UINT64 submit_start = Query_Ticks();

	// Only a frame the game recorded gets the gamma pass. A present without a recorded frame shows a
	// back buffer that may already have been through the curve.
	const bool was_recording = Recording;

	if (!Recording)
	{
		if (!present && !HasPendingUploads.load() && DirtyTextures.empty())
		{
			return;
		}
		Begin_Frame();
		if (!Recording)
		{
			return;
		}
	}

	Record_Uploads(CommandList.Get());

	bool has_render_target = FrameHasRenderTarget;
	if (present && was_recording)
	{
		// The brightness curve, the last thing before the back buffer goes to the present state.
		Apply_Gamma_Pass();
	}
	if (has_render_target)
	{
		Transition(CommandList.Get(), BackBuffers[BackBufferIndex].Get(), D3D12_RESOURCE_STATE_RENDER_TARGET, D3D12_RESOURCE_STATE_PRESENT);
	}

	Mark_GPU_Time("end");
	Finish_GPU_Times();
	Trail_End_List();
	HRESULT hr = CommandList->Close();
	Recording = false;
	FrameHasRenderTarget = false;
	if (SUCCEEDED(hr))
	{
		ID3D12CommandList * lists[] = { CommandList.Get() };
		Queue->ExecuteCommandLists(1, lists);
		TrailSubmitted = TrailNumber;
	}
	else
	{
		Log_Failure("CommandList::Close", hr);
	}

	if (present && has_render_target)
	{
		// Report each new Present error once instead of every frame.
		static HRESULT last_present_error = S_OK;
		const UINT64 present_start = Query_Ticks();
		hr = SwapChain->Present(WaitForScreen ? 1 : 0, 0);
		WaitForScreen = false;
		DX12Device_Counters.PresentTicks += Query_Ticks() - present_start;
		if (FAILED(hr) && hr != last_present_error)
		{
			Log_Failure("Present", hr);
		}
		last_present_error = FAILED(hr) ? hr : S_OK;
		if (SUCCEEDED(hr))
		{
			LastPresentedIndex = BackBufferIndex;
			HasPresented = true;
		}
	}

	Frames[FrameIndex].FenceValue = Signal_Queue();
	FrameIndex = (FrameIndex + 1) % FRAME_COUNT;
	FrameSlotPrepared = false;

	Process_Deferred();
	DX12Device_Counters.SubmitTicks += Query_Ticks() - submit_start;
	if (present)
	{
		Fold_Frame_Counters();
	}
	if (present && (FrameNumber % 300) == 0)
	{
		Write_Counters("frame", FrameNumber);

		// Heartbeat, so the log shows whether frames keep coming.
		Debug_Log("frame %llu: presented (render target selections %u, target copies %u)", FrameNumber,
			DebugTargetSelects, DebugTargetCopies);
		DebugTargetSelects = 0;
		DebugTargetCopies = 0;

		// Which game shaders drew since the last heartbeat.
		std::string used;
		for (size_t i = 0; i < GameShaderCaches.size(); ++i)
		{
			if (GameShaderCaches[i].Draws != 0)
			{
				char item[96];
				snprintf(item, sizeof(item), " %s=%u", DX12GameShaders_Get_Name((int)i), GameShaderCaches[i].Draws);
				used += item;
				GameShaderCaches[i].Draws = 0;
			}
		}
		if (!used.empty())
		{
			Debug_Log("frame %llu: game shader draws:%s", FrameNumber, used.c_str());
		}
	}
	Flush_Debug_Messages();
	++FrameNumber;
}

void DX12Device::Clear(bool clear_color, bool clear_z_stencil, unsigned argb, float z, unsigned stencil)
{
	if (!Device || (!clear_color && !clear_z_stencil))
	{
		return;
	}

	Ensure_Recording();
	if (!Recording || !FrameHasRenderTarget)
	{
		return;
	}
	// A pending upload to the target has to land before the clear, not overwrite it later.
	Record_Uploads(CommandList.Get());
	Ensure_Target_States();

	// Like Direct3D 8, clear only the current viewport of the current target.
	D3D12_RECT rect = CurrentScissor;
	if (rect.left < 0)
		rect.left = 0;
	if (rect.top < 0)
		rect.top = 0;
	if (rect.right > (LONG)Target_Width())
		rect.right = (LONG)Target_Width();
	if (rect.bottom > (LONG)Target_Height())
		rect.bottom = (LONG)Target_Height();
	if (rect.right <= rect.left || rect.bottom <= rect.top)
	{
		return;
	}

	Trail_Operation("clear");
	if (clear_color)
	{
		float color[4];
		Color_To_Float4(argb, color);
		CommandList->ClearRenderTargetView(Current_RTV(), color, 1, &rect);
	}

	// A target without a depth buffer has nothing to clear, as in Direct3D 8.
	D3D12_CPU_DESCRIPTOR_HANDLE dsv;
	DX12TextureClass * depth_texture = nullptr;
	if (clear_z_stencil && TargetHasDepth && Current_DSV(dsv, &depth_texture))
	{
		if (z < 0.0f)
			z = 0.0f;
		if (z > 1.0f)
			z = 1.0f;
		CommandList->ClearDepthStencilView(dsv, D3D12_CLEAR_FLAG_DEPTH | D3D12_CLEAR_FLAG_STENCIL, z, (UINT8)(stencil & 0xff), 1, &rect);
	}
}

void DX12Device::Set_Viewport(unsigned x, unsigned y, unsigned width, unsigned height, float min_z, float max_z)
{
	if (!Device)
	{
		return;
	}

	// Begin_Frame keeps the viewport, so this could also wait for the frame; it starts the frame
	// as it always did.
	Ensure_Recording();

	if (min_z < 0.0f)
		min_z = 0.0f;
	if (min_z > 1.0f)
		min_z = 1.0f;
	if (max_z < 0.0f)
		max_z = 0.0f;
	if (max_z > 1.0f)
		max_z = 1.0f;

	CurrentViewport.TopLeftX = (float)x;
	CurrentViewport.TopLeftY = (float)y;
	CurrentViewport.Width = (float)width;
	CurrentViewport.Height = (float)height;
	CurrentViewport.MinDepth = min_z;
	CurrentViewport.MaxDepth = max_z;

	CurrentScissor.left = (LONG)x;
	CurrentScissor.top = (LONG)y;
	CurrentScissor.right = (LONG)(x + width);
	CurrentScissor.bottom = (LONG)(y + height);

	Apply_Viewport();
}

void DX12Device::Draw(const DX12DrawDesc & desc)
{
	if (!Device)
	{
		return;
	}
	DX12StatsScope stats_scope(DX12Device_Counters.DrawTicks);
	++DX12Device_Counters.DrawCalls;
	if (desc.VertexAddress == 0 || desc.VertexStride == 0 || desc.VertexBufferSize == 0)
	{
		return;
	}

	const bool indexed = desc.IndexAddress != 0;
	if (indexed)
	{
		if (desc.IndexCount == 0 || desc.IndexBufferSize == 0)
		{
			return;
		}
		if ((unsigned long long)desc.StartIndex + desc.IndexCount > desc.IndexBufferSize / 2
			|| desc.BaseVertex < 0 || (unsigned long long)desc.BaseVertex * desc.VertexStride >= desc.VertexBufferSize)
		{
			if (!LoggedIndexOverflow)
			{
				WWDEBUG_SAY(("DX12: indexed draw out of range (indices %u+%u of %u, base vertex %d of %u), draw skipped",
					desc.StartIndex, desc.IndexCount, desc.IndexBufferSize / 2, desc.BaseVertex, desc.VertexBufferSize / desc.VertexStride));
				LoggedIndexOverflow = true;
			}
			return;
		}
	}
	else
	{
		if (desc.VertexCount == 0)
		{
			return;
		}
		if (((unsigned long long)desc.StartVertex + desc.VertexCount) * desc.VertexStride > desc.VertexBufferSize)
		{
			if (!LoggedVertexOverflow)
			{
				WWDEBUG_SAY(("DX12: draw out of range (vertices %u+%u of %u), draw skipped",
					desc.StartVertex, desc.VertexCount, desc.VertexBufferSize / desc.VertexStride));
				LoggedVertexOverflow = true;
			}
			return;
		}
	}

	D3D_PRIMITIVE_TOPOLOGY topology;
	D3D12_PRIMITIVE_TOPOLOGY_TYPE topology_type;
	switch (desc.PrimitiveType)
	{
	case PRIM_POINTLIST:
		topology = D3D_PRIMITIVE_TOPOLOGY_POINTLIST;
		topology_type = D3D12_PRIMITIVE_TOPOLOGY_TYPE_POINT;
		break;
	case PRIM_LINELIST:
		topology = D3D_PRIMITIVE_TOPOLOGY_LINELIST;
		topology_type = D3D12_PRIMITIVE_TOPOLOGY_TYPE_LINE;
		break;
	case PRIM_LINESTRIP:
		topology = D3D_PRIMITIVE_TOPOLOGY_LINESTRIP;
		topology_type = D3D12_PRIMITIVE_TOPOLOGY_TYPE_LINE;
		break;
	case PRIM_TRIANGLELIST:
		topology = D3D_PRIMITIVE_TOPOLOGY_TRIANGLELIST;
		topology_type = D3D12_PRIMITIVE_TOPOLOGY_TYPE_TRIANGLE;
		break;
	case PRIM_TRIANGLESTRIP:
		topology = D3D_PRIMITIVE_TOPOLOGY_TRIANGLESTRIP;
		topology_type = D3D12_PRIMITIVE_TOPOLOGY_TYPE_TRIANGLE;
		break;
	case PRIM_TRIANGLEFAN:
		if (!LoggedTriangleFan)
		{
			WWDEBUG_SAY(("DX12: triangle fans must be converted to lists before DX12Device::Draw, draw skipped"));
			LoggedTriangleFan = true;
		}
		return;
	default:
		return;
	}

	// Game shaders, from the handles of the Direct3D 8 state mirror. A game vertex shader reads the
	// vertex through the input layout of its Direct3D 8 vertex declaration instead of the FVF.
	int game_vs = -1;
	int game_ps = -1;
	unsigned game_layout_id = 0;
	if (desc.VertexShader != 0 && !DX12GameShaders_Resolve_Handle(desc.VertexShader, true, &game_vs, &game_layout_id))
	{
		return;
	}
	if (desc.PixelShader != 0 && !DX12GameShaders_Resolve_Handle(desc.PixelShader, false, &game_ps, nullptr))
	{
		return;
	}

	// Most draws in a row have the same vertex format.
	static FVFLayout fvf_layout;
	static unsigned fvf_layout_fvf = 0;		// 0: nothing decoded yet
	const FVFLayout * layout = &fvf_layout;
	if (game_vs >= 0)
	{
		if (game_layout_id == 0 || game_layout_id > GameLayouts.size())
		{
			return;
		}
		layout = &GameLayouts[game_layout_id - 1].Layout;
		if (layout->Size > desc.VertexStride)
		{
			if (!LoggedGameLayoutStride)
			{
				WWDEBUG_SAY(("DX12: game vertex shader declaration of %u bytes is larger than the stride %u, draw skipped", layout->Size, desc.VertexStride));
				LoggedGameLayoutStride = true;
			}
			return;
		}
	}
	else if (((desc.FVF == 0 || desc.FVF != fvf_layout_fvf) && !Decode_FVF(desc.FVF, fvf_layout)) || fvf_layout.Size > desc.VertexStride)
	{
		fvf_layout_fvf = 0;
		if (LastBadFVF != desc.FVF)
		{
			WWDEBUG_SAY(("DX12: unsupported FVF 0x%x with stride %u, draw skipped", desc.FVF, desc.VertexStride));
			LastBadFVF = desc.FVF;
		}
		return;
	}
	else
	{
		fvf_layout_fvf = desc.FVF;
	}

	Ensure_Recording();
	if (!Recording || !FrameHasRenderTarget)
	{
		return;
	}
	Record_Uploads(CommandList.Get());
	Ensure_Target_States();

	// Fixed-function shaders, derived from the Direct3D 8 state mirror.
	const unsigned * render_states = desc.RenderStates;
	const unsigned * texture_stage_states = desc.TextureStageStates;
	unsigned fallback_render_states[FFP_RS_COUNT];
	unsigned fallback_texture_stage_states[(unsigned)FFP_TSS_COUNT * DX12_MAX_STAGES];
	if (!render_states || !texture_stage_states)
	{
		DX12FFP_Fill_Fallback_States(desc, fallback_render_states, fallback_texture_stage_states);
		render_states = fallback_render_states;
		texture_stage_states = fallback_texture_stage_states;
	}

	DX12FFPKey ffp;
	DX12FFP_Build_Key(desc, render_states, texture_stage_states, game_ps >= 0, ffp);
	if (game_vs >= 0)
	{
		// Like Direct3D 8, a vertex shader writes the fog factor itself (oFog), used with
		// D3DRS_FOGENABLE, and its specular color (oD1) is added with D3DRS_SPECULARENABLE.
		ffp.PS.Fog = render_states[FFP_RS_FOGENABLE] != 0 ? 1 : 0;
		ffp.PS.FogTableMode = 0;
		if (game_ps < 0)
			ffp.PS.Specular = render_states[FFP_RS_SPECULARENABLE] != 0 ? 1 : 0;
	}

	ID3DBlob * vertex_code = nullptr;
	unsigned vertex_id = 0;
	if (game_vs >= 0)
	{
		const ShaderEntry & entry = Get_Game_Shader(game_vs, nullptr);
		vertex_code = entry.Code.Get();
		vertex_id = entry.Id;
	}
	else
	{
		if (!LastVertexShader || memcmp(&ffp.VS, &LastVSKey, sizeof(LastVSKey)) != 0)
		{
			LastVertexShader = &Get_Vertex_Shader(ffp.VS);
			LastVSKey = ffp.VS;
		}
		vertex_code = LastVertexShader->Code.Get();
		vertex_id = LastVertexShader->Id;
	}

	ID3DBlob * pixel_code = nullptr;
	unsigned pixel_id = 0;
	if (game_ps >= 0)
	{
		DX12GamePSVariant variant;
		memset(&variant, 0, sizeof(variant));
		for (unsigned stage = 0; stage < DX12_MAX_STAGES; ++stage)
		{
			variant.Projected[stage] = ffp.PS.Stages[stage].Projected;
		}
		variant.AlphaFunc = ffp.PS.AlphaFunc;
		variant.Fog = ffp.PS.Fog;
		variant.FogTableMode = ffp.PS.FogTableMode;
		const ShaderEntry & entry = Get_Game_Shader(game_ps, &variant);
		pixel_code = entry.Code.Get();
		pixel_id = entry.Id;
	}
	else
	{
		if (!LastPixelShader || memcmp(&ffp.PS, &LastPSKey, sizeof(LastPSKey)) != 0)
		{
			LastPixelShader = &Get_Pixel_Shader(ffp.PS);
			LastPSKey = ffp.PS;
		}
		pixel_code = LastPixelShader->Code.Get();
		pixel_id = LastPixelShader->Id;
	}

	if (!vertex_code || !pixel_code)
	{
		return;
	}
	if (game_vs >= 0)
	{
		++GameShaderCaches[game_vs].Draws;
	}
	if (game_ps >= 0)
	{
		++GameShaderCaches[game_ps].Draws;
	}

	// Pipeline state. States that do not matter are normalized to share pipeline states.
	PSOKey key;
	memset(&key, 0, sizeof(key));
	key.VertexShader = vertex_id;
	key.PixelShader = pixel_id;
	key.FVF = game_vs >= 0 ? 0 : desc.FVF;
	key.InputLayout = game_vs >= 0 ? game_layout_id : 0;
	key.TopologyType = (unsigned)topology_type;
	key.AlphaBlendEnable = desc.AlphaBlendEnable ? 1 : 0;
	if (desc.AlphaBlendEnable)
	{
		key.SrcBlend = desc.SrcBlend;
		key.DestBlend = desc.DestBlend;
		key.BlendOp = desc.BlendOp;
	}
	key.ColorWriteMask = desc.ColorWriteMask & 0xf;
	key.ZEnable = desc.ZEnable ? 1 : 0;
	if (desc.ZEnable)
	{
		key.ZWriteEnable = desc.ZWriteEnable ? 1 : 0;
		key.ZFunc = desc.ZFunc;
	}
	key.CullMode = desc.CullMode;
	key.FillMode = desc.FillMode;
	key.DepthBias = desc.DepthBias;
	key.RTVFormat = DXGI_FORMAT_B8G8R8A8_UNORM;
	key.DSVFormat = TargetHasDepth ? DXGI_FORMAT_D24_UNORM_S8_UINT : DXGI_FORMAT_UNKNOWN;
	if (!TargetHasDepth)
	{
		// Without a depth buffer Direct3D 8 skips the depth and stencil tests.
		key.ZEnable = 0;
		key.ZWriteEnable = 0;
		key.ZFunc = 0;
		key.DepthBias = 0;
	}

	// Stencil, from the render state mirror (the fallback states leave it off). Masks such as
	// 0x80808080 are truncated to the 8 bits of the D24S8 stencil plane.
	bool stencil = TargetHasDepth && render_states[FFP_RS_STENCILENABLE] != 0;
	if (stencil)
	{
		unsigned fail = render_states[FFP_RS_STENCILFAIL];
		unsigned zfail = render_states[FFP_RS_STENCILZFAIL];
		unsigned pass = render_states[FFP_RS_STENCILPASS];
		unsigned func = render_states[FFP_RS_STENCILFUNC];
		key.StencilEnable = 1;
		key.StencilFail = (fail >= STENCILOP_KEEP && fail <= STENCILOP_DECR) ? fail : STENCILOP_KEEP;
		key.StencilZFail = (zfail >= STENCILOP_KEEP && zfail <= STENCILOP_DECR) ? zfail : STENCILOP_KEEP;
		key.StencilPass = (pass >= STENCILOP_KEEP && pass <= STENCILOP_DECR) ? pass : STENCILOP_KEEP;
		key.StencilFunc = (func >= CMP_NEVER && func <= CMP_ALWAYS) ? func : CMP_ALWAYS;
		key.StencilReadMask = render_states[FFP_RS_STENCILMASK] & 0xff;
		key.StencilWriteMask = render_states[FFP_RS_STENCILWRITEMASK] & 0xff;
	}

	ID3D12PipelineState * pso = Get_Pipeline_State(key, *layout, vertex_code, pixel_code);
	if (!pso)
	{
		return;
	}

	// Textures. Stages that do not sample their texture get the white texture; a game pixel shader
	// may sample every stage.
	D3D12_RESOURCE_BARRIER barriers[DX12_MAX_STAGES];
	unsigned barrier_count = 0;
	D3D12_GPU_DESCRIPTOR_HANDLE textures[DX12_MAX_STAGES];
	D3D12_GPU_DESCRIPTOR_HANDLE samplers[DX12_MAX_STAGES];
	for (int stage = 0; stage < DX12_MAX_STAGES; ++stage)
	{
		bool sampled = game_ps >= 0 || ffp.PS.Stages[stage].Texture == FFP_TEXTURE_SAMPLED;
		textures[stage] = Bind_Texture(sampled ? desc.Textures[stage] : nullptr, barriers, barrier_count);
		samplers[stage] = sampled ? Get_Stage_Sampler(stage, desc.MinFilter[stage], desc.MagFilter[stage], desc.MipFilter[stage],
			desc.AddressU[stage], desc.AddressV[stage], desc.MaxAnisotropy[stage],
			desc.Textures[stage] ? desc.Textures[stage]->Get_Min_LOD() : 0) : DefaultSampler;
	}
	if (barrier_count > 0)
	{
		CommandList->ResourceBarrier(barrier_count, barriers);
		DX12Device_Counters.Barriers += barrier_count;
	}

	DX12FFPViewport viewport;
	viewport.X = CurrentViewport.TopLeftX;
	viewport.Y = CurrentViewport.TopLeftY;
	viewport.Width = CurrentViewport.Width;
	viewport.Height = CurrentViewport.Height;
	viewport.MinZ = CurrentViewport.MinDepth;
	viewport.MaxZ = CurrentViewport.MaxDepth;

	DX12VSConstants vs;
	DX12PSConstants ps;
	DX12FFP_Fill_Constants(desc, render_states, ffp, viewport, vs, ps);

	UINT64 vs_gpu = Upload_Constants(&vs, sizeof(vs), &LastVSConstants, LastVSConstantsGPU);
	UINT64 ps_gpu = Upload_Constants(&ps, sizeof(ps), &LastPSConstants, LastPSConstantsGPU);
	if (vs_gpu == 0 || ps_gpu == 0)
	{
		return;
	}

	// The Direct3D 8 shader constant registers. Without a game shader the root parameter gets any
	// valid address, which no shader reads.
	UINT64 game_vs_gpu = vs_gpu;
	UINT64 game_ps_gpu = ps_gpu;
	if (game_vs >= 0)
	{
		DX12GameVSConstants game_vs_constants;
		if (desc.VertexShaderConstants)
			memcpy(game_vs_constants.C, desc.VertexShaderConstants, sizeof(game_vs_constants.C));
		else
			memset(game_vs_constants.C, 0, sizeof(game_vs_constants.C));
		game_vs_gpu = Upload_Constants(&game_vs_constants, sizeof(game_vs_constants), &LastGameVSConstants, LastGameVSConstantsGPU);
	}
	if (game_ps >= 0)
	{
		// ps.1.x constant registers hold -1 .. 1.
		DX12GamePSConstants game_ps_constants;
		for (unsigned i = 0; i < DX12_MAX_PS_CONSTANTS; ++i)
		{
			for (unsigned c = 0; c < 4; ++c)
			{
				float value = desc.PixelShaderConstants ? desc.PixelShaderConstants[i * 4 + c] : 0.0f;
				game_ps_constants.C[i][c] = value < -1.0f ? -1.0f : (value > 1.0f ? 1.0f : value);
			}
		}
		for (unsigned stage = 0; stage < DX12_MAX_STAGES; ++stage)
		{
			const unsigned * t = texture_stage_states + stage * FFP_TSS_COUNT;
			const unsigned matrix[4] = { t[FFP_TSS_BUMPENVMAT00], t[FFP_TSS_BUMPENVMAT01], t[FFP_TSS_BUMPENVMAT10], t[FFP_TSS_BUMPENVMAT11] };
			memcpy(game_ps_constants.BumpEnvMat[stage], matrix, sizeof(matrix));
			memcpy(&game_ps_constants.BumpEnvLuminance[stage][0], &t[FFP_TSS_BUMPENVLSCALE], sizeof(float));
			memcpy(&game_ps_constants.BumpEnvLuminance[stage][1], &t[FFP_TSS_BUMPENVLOFFSET], sizeof(float));
			game_ps_constants.BumpEnvLuminance[stage][2] = 0.0f;
			game_ps_constants.BumpEnvLuminance[stage][3] = 0.0f;
		}
		game_ps_gpu = Upload_Constants(&game_ps_constants, sizeof(game_ps_constants), &LastGamePSConstants, LastGamePSConstantsGPU);
	}
	if (game_vs_gpu == 0 || game_ps_gpu == 0)
	{
		return;
	}

	if (pso != BoundPipelineState)
	{
		CommandList->SetPipelineState(pso);
		BoundPipelineState = pso;
		++DX12Device_Counters.PipelineBinds;
	}
	if (topology != BoundTopology)
	{
		CommandList->IASetPrimitiveTopology(topology);
		BoundTopology = topology;
	}
	if (stencil)
	{
		UINT stencil_ref = render_states[FFP_RS_STENCILREF] & 0xff;
		if (stencil_ref != BoundStencilRef)
		{
			CommandList->OMSetStencilRef(stencil_ref);
			BoundStencilRef = stencil_ref;
		}
	}

	// Only what differs from the bindings already on the command list is set (Invalidate_Draw_Bindings).
	D3D12_VERTEX_BUFFER_VIEW vertex_view;
	vertex_view.BufferLocation = desc.VertexAddress;
	vertex_view.SizeInBytes = desc.VertexBufferSize;
	vertex_view.StrideInBytes = desc.VertexStride;
	if (!BoundVertexViewValid || BoundVertexView.BufferLocation != vertex_view.BufferLocation
		|| BoundVertexView.SizeInBytes != vertex_view.SizeInBytes || BoundVertexView.StrideInBytes != vertex_view.StrideInBytes)
	{
		CommandList->IASetVertexBuffers(0, 1, &vertex_view);
		BoundVertexView = vertex_view;
		BoundVertexViewValid = true;
	}

	if (indexed)
	{
		D3D12_INDEX_BUFFER_VIEW index_view;
		index_view.BufferLocation = desc.IndexAddress;
		index_view.SizeInBytes = desc.IndexBufferSize;
		index_view.Format = DXGI_FORMAT_R16_UINT;
		if (!BoundIndexViewValid || BoundIndexView.BufferLocation != index_view.BufferLocation
			|| BoundIndexView.SizeInBytes != index_view.SizeInBytes || BoundIndexView.Format != index_view.Format)
		{
			CommandList->IASetIndexBuffer(&index_view);
			BoundIndexView = index_view;
			BoundIndexViewValid = true;
		}
	}

	const UINT64 cbvs[ROOT_TEXTURES] = { vs_gpu, ps_gpu, game_ps_gpu, game_vs_gpu };
	static_assert(ROOT_VS_CONSTANTS == 0 && ROOT_PS_CONSTANTS == 1 && ROOT_GAME_PS_CONSTANTS == 2 && ROOT_GAME_VS_CONSTANTS == 3,
		"the constant buffer root parameters come first, in this order");
	for (unsigned index = 0; index < ROOT_TEXTURES; ++index)
	{
		if (BoundRootCBV[index] != cbvs[index])
		{
			CommandList->SetGraphicsRootConstantBufferView(index, cbvs[index]);
			BoundRootCBV[index] = cbvs[index];
			++DX12Device_Counters.RootParameterSets;
		}
		else
		{
			++DX12Device_Counters.RootParameterSetsSkipped;
		}
	}
	for (unsigned stage = 0; stage < DX12_MAX_STAGES; ++stage)
	{
		if (BoundRootTable[stage] != textures[stage].ptr)
		{
			CommandList->SetGraphicsRootDescriptorTable(ROOT_TEXTURES + stage, textures[stage]);
			BoundRootTable[stage] = textures[stage].ptr;
			++DX12Device_Counters.RootParameterSets;
		}
		else
		{
			++DX12Device_Counters.RootParameterSetsSkipped;
		}
		if (BoundRootTable[DX12_MAX_STAGES + stage] != samplers[stage].ptr)
		{
			CommandList->SetGraphicsRootDescriptorTable(ROOT_SAMPLERS + stage, samplers[stage]);
			BoundRootTable[DX12_MAX_STAGES + stage] = samplers[stage].ptr;
			++DX12Device_Counters.RootParameterSets;
		}
		else
		{
			++DX12Device_Counters.RootParameterSetsSkipped;
		}
	}

	++DX12Device_Counters.DrawsRecorded;
	if (TrailList)
	{
		Trail_Draw(desc, indexed ? desc.IndexCount : desc.VertexCount, game_vs, game_ps);
	}
	if (indexed)
	{
		CommandList->DrawIndexedInstanced(desc.IndexCount, 1, desc.StartIndex, desc.BaseVertex, 0);
	}
	else
	{
		CommandList->DrawInstanced(desc.VertexCount, 1, desc.StartVertex, 0);
	}
}

unsigned DX12Device::Allocate_SRV_Slot()
{
	std::lock_guard<std::mutex> lock(ResourceMutex);
	if (!FreeSRVSlots.empty())
	{
		unsigned slot = FreeSRVSlots.back();
		FreeSRVSlots.pop_back();
		return slot;
	}
	if (NextSRVSlot < SRV_HEAP_SIZE)
	{
		return NextSRVSlot++;
	}
	WWDEBUG_SAY(("DX12: out of shader resource view slots"));
	return 0;
}

void DX12Device::Free_SRV_Slot(unsigned slot)
{
	if (slot == 0 || slot >= SRV_HEAP_SIZE || !Device)
	{
		return;
	}
	std::lock_guard<std::mutex> lock(ResourceMutex);
	DeferredSlot deferred;
	deferred.FenceValue = NextFenceValue;
	deferred.Slot = slot;
	DeferredSRVFrees.push_back(deferred);
}

unsigned DX12Device::Allocate_RTV_Slot()
{
	{
		std::lock_guard<std::mutex> lock(ResourceMutex);
		if (!FreeRTVSlots.empty())
		{
			unsigned slot = FreeRTVSlots.back();
			FreeRTVSlots.pop_back();
			return slot;
		}
		if (NextRTVSlot < RTV_HEAP_SIZE)
		{
			return NextRTVSlot++;
		}
		if (LoggedRTVHeapFull)
		{
			return 0;
		}
		LoggedRTVHeapFull = true;
	}
	// Reported once; render targets created from here on (projected shadow textures) are missing.
	WWDEBUG_SAY(("DX12: out of render target view slots (%d)", (int)RTV_HEAP_SIZE - BACK_BUFFER_COUNT));
	Debug_Log("frame %llu: out of render target view slots (%d), further render targets are not created",
		Get_Frame_Number(), (int)RTV_HEAP_SIZE - BACK_BUFFER_COUNT);
	Flush_Debug_Log_Now();
	return 0;
}

void DX12Device::Free_RTV_Slot(unsigned slot)
{
	if (slot < BACK_BUFFER_COUNT || slot >= RTV_HEAP_SIZE || !Device)
	{
		return;
	}
	std::lock_guard<std::mutex> lock(ResourceMutex);
	FreeRTVSlots.push_back(slot);
}

unsigned DX12Device::Allocate_DSV_Slot()
{
	{
		std::lock_guard<std::mutex> lock(ResourceMutex);
		if (!FreeDSVSlots.empty())
		{
			unsigned slot = FreeDSVSlots.back();
			FreeDSVSlots.pop_back();
			return slot;
		}
		if (NextDSVSlot < DSV_HEAP_SIZE)
		{
			return NextDSVSlot++;
		}
		if (LoggedDSVHeapFull)
		{
			return 0;
		}
		LoggedDSVHeapFull = true;
	}
	// Reported once; depth targets created from here on are missing.
	WWDEBUG_SAY(("DX12: out of depth stencil view slots (%d)", (int)DSV_HEAP_SIZE - 1));
	Debug_Log("frame %llu: out of depth stencil view slots (%d), further depth targets are not created",
		Get_Frame_Number(), (int)DSV_HEAP_SIZE - 1);
	Flush_Debug_Log_Now();
	return 0;
}

void DX12Device::Free_DSV_Slot(unsigned slot)
{
	if (slot == 0 || slot >= DSV_HEAP_SIZE || !Device)
	{
		return;
	}
	std::lock_guard<std::mutex> lock(ResourceMutex);
	FreeDSVSlots.push_back(slot);
}

void DX12Device::Set_Render_Target(DX12TextureClass * color, DX12TextureClass * depth, bool use_default_depth)
{
	if (!Device)
	{
		return;
	}
	WWASSERT(Is_Main_Thread());

	if (color && (!color->Is_Render_Target() || !color->Peek_Resource()))
	{
		WWDEBUG_SAY(("DX12: Set_Render_Target with a texture that is not a render target, using the back buffer"));
		color = nullptr;
	}
	if (depth && (!depth->Is_Depth_Target() || !depth->Peek_Resource()))
	{
		WWDEBUG_SAY(("DX12: Set_Render_Target with a texture that is not a depth target, using no depth buffer"));
		depth = nullptr;
		use_default_depth = false;
	}
	if (!color)
	{
		// The back buffer always uses the default depth buffer. Restoring the back buffer is a no-op
		// when no texture is selected, so it must never be left with another depth buffer or none.
		depth = nullptr;
		use_default_depth = true;
	}

	if (color != TargetColor)
	{
		if (color)
			color->Add_Ref();
		if (TargetColor)
			TargetColor->Release_Ref();
		TargetColor = color;
	}
	if (depth != TargetDepth)
	{
		if (depth)
			depth->Add_Ref();
		if (TargetDepth)
			TargetDepth->Release_Ref();
		TargetDepth = depth;
	}
	TargetDefaultDepth = use_default_depth;
	if (color)
	{
		++DebugTargetSelects;
	}

	// Outside a frame, Begin_Frame binds the targets and applies the viewport.
	Bind_Targets();
	Set_Full_Viewport();
}

DX12TextureClass * DX12Device::Peek_Render_Target()
{
	return TargetColor;
}

unsigned DX12Device::Get_Target_Width()
{
	return Target_Width();
}

unsigned DX12Device::Get_Target_Height()
{
	return Target_Height();
}

bool DX12Device::Copy_Target_To_Texture(DX12TextureClass * dest, const tagRECT * src_rect, int dest_x, int dest_y)
{
	if (!Device || !dest || dest->Is_CPU_Only() || dest->Is_Depth_Target() || !dest->Peek_Resource()
		|| dest->Get_DXGI_Format() != (unsigned)DXGI_FORMAT_B8G8R8A8_UNORM || dest == TargetColor)
	{
		return false;
	}
	WWASSERT(Is_Main_Thread());

	Ensure_Recording();
	if (!Recording || !FrameHasRenderTarget)
	{
		return false;
	}
	// A pending upload to dest has to land before the copy, not overwrite it later.
	Record_Uploads(CommandList.Get());
	Ensure_Target_States();

	LONG left = 0;
	LONG top = 0;
	LONG right = (LONG)Target_Width();
	LONG bottom = (LONG)Target_Height();
	if (src_rect)
	{
		const RECT * r = reinterpret_cast<const RECT *>(src_rect);
		left = std::max(left, r->left);
		top = std::max(top, r->top);
		right = std::min(right, r->right);
		bottom = std::min(bottom, r->bottom);
		// The destination position follows the clipped source corner.
		dest_x += left - r->left;
		dest_y += top - r->top;
	}
	if (dest_x < 0)
	{
		left -= dest_x;
		dest_x = 0;
	}
	if (dest_y < 0)
	{
		top -= dest_y;
		dest_y = 0;
	}
	right = std::min(right, left + (LONG)dest->Get_Width() - dest_x);
	bottom = std::min(bottom, top + (LONG)dest->Get_Height() - dest_y);
	if (right <= left || bottom <= top)
	{
		return false;
	}

	ID3D12Resource * source = TargetColor ? TargetColor->Peek_Resource() : BackBuffers[BackBufferIndex].Get();

	Trail_Operation("copy of the picture into a texture");
	// A render target that was never drawn into gets defined contents outside the copied rectangle.
	Initialize_Target(dest);

	D3D12_RESOURCE_BARRIER barriers[2];
	unsigned barrier_count = 0;
	barriers[barrier_count++] = Make_Transition(source, D3D12_RESOURCE_STATE_RENDER_TARGET, D3D12_RESOURCE_STATE_COPY_SOURCE);
	if (dest->Get_State() != (unsigned)D3D12_RESOURCE_STATE_COPY_DEST)
	{
		barriers[barrier_count++] = Make_Transition(dest->Peek_Resource(), (D3D12_RESOURCE_STATES)dest->Get_State(), D3D12_RESOURCE_STATE_COPY_DEST);
		dest->Set_State(D3D12_RESOURCE_STATE_COPY_DEST);
	}
	CommandList->ResourceBarrier(barrier_count, barriers);
	DX12Device_Counters.Barriers += barrier_count;

	D3D12_TEXTURE_COPY_LOCATION dst;
	memset(&dst, 0, sizeof(dst));
	dst.pResource = dest->Peek_Resource();
	dst.Type = D3D12_TEXTURE_COPY_TYPE_SUBRESOURCE_INDEX;
	dst.SubresourceIndex = 0;

	D3D12_TEXTURE_COPY_LOCATION src;
	memset(&src, 0, sizeof(src));
	src.pResource = source;
	src.Type = D3D12_TEXTURE_COPY_TYPE_SUBRESOURCE_INDEX;
	src.SubresourceIndex = 0;

	D3D12_BOX box;
	box.left = (UINT)left;
	box.top = (UINT)top;
	box.front = 0;
	box.right = (UINT)right;
	box.bottom = (UINT)bottom;
	box.back = 1;

	CommandList->CopyTextureRegion(&dst, (UINT)dest_x, (UINT)dest_y, 0, &src, &box);
	++DebugTargetCopies;
	Transition(CommandList.Get(), source, D3D12_RESOURCE_STATE_COPY_SOURCE, D3D12_RESOURCE_STATE_RENDER_TARGET);
	return true;
}

void DX12Device::Apply_Scene_Look(const DX12SceneLook & look)
{
	Mark_GPU_Time("look");
	Draw_Look(look);
}

void DX12Device::Drop_Scene_Look()
{
	if (LookTargets[LOOK_SCENE].Resource || LookGround.Resource || LookSolid.Resource)
	{
		Release_Look_Targets();
	}
}

void DX12Device::Mark_GPU_Time(const char * name)
{
	TrailPass = name;
	if (!DX12Device_Stats || !Recording || !GPUTimeResults)
	{
		return;
	}
	GPUTimeFrame & frame = GPUTimeFrames[FrameIndex];
	if (frame.Count < GPU_MARKS)
	{
		CommandList->EndQuery(GPUTimeHeap.Get(), D3D12_QUERY_TYPE_TIMESTAMP, FrameIndex * GPU_MARKS + frame.Count);
		frame.Names[frame.Count++] = name;
	}
}

void DX12Device::Keep_Ground_Depth()
{
	Keep_Look_Depth(LookGround);
}

void DX12Device::Keep_Solid_Depth()
{
	Keep_Look_Depth(LookSolid);
}

void DX12Device::Set_Gamma_Ramp(const unsigned short * red, const unsigned short * green, const unsigned short * blue)
{
	const unsigned short * channels[3] = { red, green, blue };
	bool identity = true;
	bool changed = false;
	for (int c = 0; c < 3; ++c)
	{
		for (int i = 0; i < 256; ++i)
		{
			const unsigned short value = channels[c][i];
			if (GammaRamp[c][i] != value)
			{
				changed = true;
				GammaRamp[c][i] = value;
			}
			// Within one 8-bit step (257) of i * 257 counts as the identity. The Direct3D 8 ramp is built
			// from i / 256, so the default settings give 65535 * i / 256 instead of 65535 * i / 255: the
			// same 8-bit value or one below it (255 -> 254), which is treated as no curve.
			const int difference = (int)value - i * 257;
			if (difference > 257 || difference < -257)
			{
				identity = false;
			}
		}
	}
	GammaRampIsIdentity = identity;
	if (changed)
	{
		GammaLUTDirty = true;
		GammaFailed = false;
	}
}

DX12TextureClass * DX12Device::Read_Back_Buffer()
{
	if (!Device || !SwapChain)
	{
		return nullptr;
	}
	WWASSERT(Is_Main_Thread());

	const bool in_frame = Recording;
	ID3D12Resource * source = nullptr;
	D3D12_RESOURCE_STATES source_state = D3D12_RESOURCE_STATE_PRESENT;
	if (in_frame)
	{
		if (!FrameHasRenderTarget)
		{
			return nullptr;
		}
		source = BackBuffers[BackBufferIndex].Get();
		source_state = D3D12_RESOURCE_STATE_RENDER_TARGET;
	}
	else
	{
		if (!HasPresented)
		{
			return nullptr;
		}
		source = BackBuffers[LastPresentedIndex].Get();
		source_state = D3D12_RESOURCE_STATE_PRESENT;
	}
	if (!source)
	{
		return nullptr;
	}

	D3D12_RESOURCE_DESC desc = source->GetDesc();
	D3D12_PLACED_SUBRESOURCE_FOOTPRINT footprint;
	UINT num_rows = 0;
	UINT64 row_size = 0;
	UINT64 total = 0;
	D3D->GetCopyableFootprints(&desc, 0, 1, 0, &footprint, &num_rows, &row_size, &total);
	if (total == 0 || total == ~0ull)
	{
		return nullptr;
	}

	D3D12_HEAP_PROPERTIES heap;
	memset(&heap, 0, sizeof(heap));
	heap.Type = D3D12_HEAP_TYPE_READBACK;

	D3D12_RESOURCE_DESC buffer_desc;
	memset(&buffer_desc, 0, sizeof(buffer_desc));
	buffer_desc.Dimension = D3D12_RESOURCE_DIMENSION_BUFFER;
	buffer_desc.Width = total;
	buffer_desc.Height = 1;
	buffer_desc.DepthOrArraySize = 1;
	buffer_desc.MipLevels = 1;
	buffer_desc.Format = DXGI_FORMAT_UNKNOWN;
	buffer_desc.SampleDesc.Count = 1;
	buffer_desc.Layout = D3D12_TEXTURE_LAYOUT_ROW_MAJOR;

	ComPtr<ID3D12Resource> readback;
	HRESULT hr = D3D->CreateCommittedResource(&heap, D3D12_HEAP_FLAG_NONE, &buffer_desc, D3D12_RESOURCE_STATE_COPY_DEST, nullptr, IID_PPV_ARGS(&readback));
	if (FAILED(hr))
	{
		Log_Failure("CreateCommittedResource (readback buffer)", hr);
		return nullptr;
	}

	ID3D12GraphicsCommandList * list = CommandList.Get();
	if (!in_frame)
	{
		if (FAILED(UploadAllocator->Reset()) || FAILED(UploadList->Reset(UploadAllocator.Get(), nullptr)))
		{
			WWDEBUG_SAY(("DX12: could not reset the upload command list"));
			return nullptr;
		}
		list = UploadList.Get();
	}

	D3D12_TEXTURE_COPY_LOCATION dst;
	memset(&dst, 0, sizeof(dst));
	dst.pResource = readback.Get();
	dst.Type = D3D12_TEXTURE_COPY_TYPE_PLACED_FOOTPRINT;
	dst.PlacedFootprint = footprint;

	D3D12_TEXTURE_COPY_LOCATION src;
	memset(&src, 0, sizeof(src));
	src.pResource = source;
	src.Type = D3D12_TEXTURE_COPY_TYPE_SUBRESOURCE_INDEX;
	src.SubresourceIndex = 0;

	Transition(list, source, source_state, D3D12_RESOURCE_STATE_COPY_SOURCE);
	list->CopyTextureRegion(&dst, 0, 0, 0, &src, nullptr);
	Transition(list, source, D3D12_RESOURCE_STATE_COPY_SOURCE, source_state);

	if (in_frame)
	{
		if (!Flush_Frame_And_Wait())
		{
			return nullptr;
		}
	}
	else
	{
		hr = UploadList->Close();
		if (FAILED(hr))
		{
			Log_Failure("Close (readback)", hr);
			return nullptr;
		}
		ID3D12CommandList * lists[] = { UploadList.Get() };
		Queue->ExecuteCommandLists(1, lists);
		Wait_For_Fence(Signal_Queue(), DX12_WAIT_FLUSH);
	}

	const unsigned width = (unsigned)desc.Width;
	const unsigned height = desc.Height;
	DX12TextureClass * texture = DX12TextureClass::Create(width, height, WW3D_FORMAT_A8R8G8B8, 1, true, true);
	if (!texture)
	{
		return nullptr;
	}

	unsigned char * mapped = nullptr;
	D3D12_RANGE read_range = { 0, (SIZE_T)total };
	hr = readback->Map(0, &read_range, (void **)&mapped);
	if (FAILED(hr) || !mapped)
	{
		Log_Failure("Map (readback buffer)", hr);
		texture->Release_Ref();
		return nullptr;
	}

	int pitch = 0;
	unsigned char * dest = static_cast<unsigned char *>(texture->Lock(0, &pitch));
	if (dest)
	{
		const unsigned rows = std::min(height, (unsigned)num_rows);
		const size_t row_bytes = std::min((size_t)width * 4, (size_t)row_size);
		for (unsigned y = 0; y < rows; ++y)
		{
			memcpy(dest + (size_t)y * pitch, mapped + footprint.Offset + (size_t)y * footprint.Footprint.RowPitch, row_bytes);
		}
		texture->Unlock(0);
	}
	D3D12_RANGE no_write = { 0, 0 };
	readback->Unmap(0, &no_write);
	return texture;
}

static void Defer_Resource(ID3D12Resource * resource, UINT64 pool_key, UINT64 bytes, unsigned state)
{
	if (!resource)
	{
		return;
	}
	if (!DX12Device::Is_Active())
	{
		resource->Release();
		return;
	}
	std::lock_guard<std::mutex> lock(ResourceMutex);
	DeferredRelease deferred = { NextFenceValue, resource, pool_key, bytes, state };
	DeferredReleases.push_back(deferred);
}

static ID3D12Resource * Take_From_Pool(UINT64 pool_key, unsigned * state)
{
	std::lock_guard<std::mutex> lock(ResourceMutex);
	std::map<UINT64, std::vector<PooledResource> >::iterator it = ResourcePool.find(pool_key);
	if (it == ResourcePool.end() || it->second.empty())
	{
		return nullptr;
	}
	const PooledResource pooled = it->second.back();
	it->second.pop_back();
	ResourcePoolBytes -= pooled.Bytes;
	if (state)
	{
		*state = pooled.State;
	}
	return pooled.Resource;
}

bool DX12Device::May_Frame_Be_In_Use(unsigned long long frame)
{
	// A frame waits for the slot of the frame FRAME_COUNT before it, but maybe not before its first draw.
	return frame + FRAME_COUNT >= Get_Frame_Number();
}

void DX12Device::Release_When_Idle(ID3D12Resource * resource)
{
	Defer_Resource(resource, 0, 0, 0);
}

unsigned long long DX12Device::Round_Upload_Size(unsigned long long size)
{
	if (size > POOLED_UPLOAD_MAX_SIZE)
	{
		return size;
	}
	UINT64 rounded = POOLED_UPLOAD_MIN_SIZE;
	while (rounded < size)
	{
		rounded *= 2;
	}
	return rounded;
}

ID3D12Resource * DX12Device::Acquire_Upload_Buffer(unsigned long long size, bool video_memory)
{
	return size > POOLED_UPLOAD_MAX_SIZE ? nullptr : Take_From_Pool(Round_Upload_Size(size) | (video_memory ? POOL_KEY_VIDEO_MEMORY : 0), nullptr);
}

void DX12Device::Recycle_Upload_Buffer(ID3D12Resource * resource)
{
	const UINT64 size = resource ? resource->GetDesc().Width : 0;
	const bool pooled = size >= POOLED_UPLOAD_MIN_SIZE && size <= POOLED_UPLOAD_MAX_SIZE && Round_Upload_Size(size) == size;
	D3D12_HEAP_PROPERTIES heap;
	memset(&heap, 0, sizeof(heap));
	const bool video_memory = pooled && SUCCEEDED(resource->GetHeapProperties(&heap, nullptr)) && heap.Type == (D3D12_HEAP_TYPE)DX12_HEAP_TYPE_GPU_UPLOAD;
	Defer_Resource(resource, pooled ? size | (video_memory ? POOL_KEY_VIDEO_MEMORY : 0) : 0, size, 0);
}

static UINT64 Text_Texture_Key(unsigned width, unsigned height)
{
	return POOL_KEY_TEXTURE | ((UINT64)width << 32) | height;
}

ID3D12Resource * DX12Device::Acquire_Text_Texture(unsigned width, unsigned height, unsigned & state)
{
	return Take_From_Pool(Text_Texture_Key(width, height), &state);
}

void DX12Device::Recycle_Text_Texture(ID3D12Resource * resource, unsigned width, unsigned height, unsigned state)
{
	const bool pooled = width <= POOLED_TEXT_TEXTURE_MAX_SIZE && height <= POOLED_TEXT_TEXTURE_MAX_SIZE;
	const UINT64 bytes = (UINT64)width * height * 4;
	Defer_Resource(resource, pooled ? Text_Texture_Key(width, height) : 0, bytes < 65536 ? 65536 : bytes, state);
}

void DX12Device::Queue_Dirty_Texture(DX12TextureClass * texture)
{
	if (!texture)
	{
		return;
	}
	if (!Device)
	{
		// Nothing records uploads without a device; this drops the dirty marks.
		texture->Upload_Dirty_Levels();
		return;
	}
	texture->Add_Ref();
	DirtyTextures.push_back(texture);
}

void DX12Device::Queue_Texture_Upload(DX12TextureClass * texture, unsigned level, ID3D12Resource * upload)
{
	if (!upload)
	{
		return;
	}
	if (!Device || !texture)
	{
		upload->Release();
		return;
	}

	UINT64 bytes = upload->GetDesc().Width;
	bool too_many;
	{
		std::lock_guard<std::mutex> lock(ResourceMutex);
		texture->Add_Ref();
		PendingUpload pending;
		pending.Texture = texture;
		pending.Level = level;
		pending.Upload = upload;
		pending.Bytes = bytes;
		PendingUploads.push_back(pending);
		PendingUploadBytes += bytes;
		HasPendingUploads = true;
		too_many = PendingUploadBytes > MAX_PENDING_UPLOAD_BYTES;
		++DX12Device_Counters.TextureUploads;
		DX12Device_Counters.TextureUploadBytes += bytes;
	}

	// Loading screens create many textures between frames; do not let the staging memory pile up.
	// Not while Flush_Dirty_Textures queues uploads, which runs inside the recording of uploads.
	if (too_many && Is_Main_Thread() && !UploadingDirtyTextures)
	{
		if (Recording)
			Record_Uploads(CommandList.Get());
		else
			Execute_Uploads_Now();
	}
}

bool DX12Device::Allocate_Frame_Memory(unsigned size, void ** cpu, unsigned long long * gpu)
{
	if (!Device || !cpu || !gpu)
	{
		return false;
	}
	WWASSERT(Is_Main_Thread());

	if (size > 0xffffffffu - (CONSTANT_ALIGNMENT - 1))
	{
		return false;
	}
	unsigned aligned = (size + (CONSTANT_ALIGNMENT - 1)) & ~(unsigned)(CONSTANT_ALIGNMENT - 1);
	if (aligned == 0)
	{
		aligned = CONSTANT_ALIGNMENT;
	}

	Prepare_Frame_Slot();
	FrameSlot & frame = Frames[FrameIndex];

	FramePage * page = frame.Extra.empty() ? &frame.Memory : &frame.Extra.back();
	if (!page->Resource || aligned > page->Size - page->Offset)
	{
		// Overflow goes to an extra page; the next use of this slot gets one big enough page.
		FramePage extra;
		unsigned extra_size = aligned > FRAME_MEMORY_EXTRA_PAGE_SIZE ? aligned : FRAME_MEMORY_EXTRA_PAGE_SIZE;
		if (!Create_Frame_Page(extra_size, extra))
		{
			return false;
		}
		frame.Extra.push_back(extra);
		page = &frame.Extra.back();
	}

	*cpu = page->CPU + page->Offset;
	*gpu = page->GPU + page->Offset;
	page->Offset += aligned;
	DX12Device_Counters.FrameMemoryBytes += aligned;
	return true;
}

void DX12Device::Register_Game_Shader(const char * name, bool vertex_shader, const char * hlsl_source, const char * entry_point)
{
	const int index = DX12GameShaders_Register(name, vertex_shader, hlsl_source, entry_point);
	if (index < 0)
	{
		WWDEBUG_SAY(("DX12: game shader registration of %s rejected", name ? name : "(null)"));
		Debug_Log("game shader registration of %s rejected (empty name, source or entry point, or a reserved entry point)", name ? name : "(null)");
		return;
	}

	// A new registration, or new source for an existing one: compile it again on next use.
	if ((size_t)index >= GameShaderCaches.size())
	{
		GameShaderCaches.resize(index + 1);
	}
	else
	{
		GameShaderCaches[index] = GameShaderCache();
	}
	Debug_Log("registered game %s shader %s (entry point %s)", vertex_shader ? "vertex" : "pixel", name, entry_point);
}

bool DX12Device::Is_Game_Shader_Registered(const char * name, bool vertex_shader)
{
	return DX12GameShaders_Find(name, vertex_shader) >= 0;
}

unsigned DX12Device::Create_Game_Shader(const char * name, bool vertex_shader, const unsigned * declaration)
{
	if (!Device || !DX12_GAME_SHADERS_ENABLED || !name)
	{
		return 0;
	}
	WWASSERT(Is_Main_Thread());

	const char * kind = vertex_shader ? "vertex" : "pixel";
	const int index = DX12GameShaders_Find(name, vertex_shader);
	if (index < 0)
	{
		Debug_Log("game %s shader %s is not registered; the game falls back", kind, name);
		return 0;
	}

	unsigned layout_id = 0;
	if (vertex_shader)
	{
		DX12GameInputLayout source;
		std::string error;
		if (!DX12GameShaders_Parse_Declaration(declaration, source, error))
		{
			WWDEBUG_SAY(("DX12: game vertex shader %s: %s", name, error.c_str()));
			Debug_Log("game vertex shader %s: unsupported vertex declaration: %s", name, error.c_str());
			return 0;
		}
		for (unsigned i = 0; i < source.ElementCount; ++i)
		{
			if (source.Elements[i].Format == DXGI_FORMAT_B8G8R8A8_UNORM && !ColorVertexFormatSupported)
			{
				Debug_Log("game vertex shader %s: D3DVSDT_D3DCOLOR inputs are not supported by this adapter", name);
				return 0;
			}
		}
		layout_id = Intern_Game_Layout(source);
	}

	// Compiled now (the plain variant for a pixel shader) so a shader that does not compile fails here
	// and the game falls back, instead of drawing nothing.
	const ShaderEntry & entry = Get_Game_Shader(index, nullptr);
	if (!entry.Code)
	{
		WWDEBUG_SAY(("DX12: game %s shader %s does not compile", kind, name));
		Debug_Log("game %s shader %s does not compile; the game falls back", kind, name);
		return 0;
	}

	const unsigned handle = DX12GameShaders_Allocate_Handle(index, vertex_shader, layout_id);
	Debug_Log("created game %s shader %s, handle 0x%x", kind, name, handle);
	return handle;
}

void DX12Device::Delete_Game_Shader(unsigned handle)
{
	DX12GameShaders_Free_Handle(handle);
}

bool DX12Device::Is_Game_Shader(unsigned handle, bool vertex_shader)
{
	return DX12GameShaders_Resolve_Handle(handle, vertex_shader, nullptr, nullptr);
}

// -perfLog hitch log: the counters of the frames presented since the last call, in ticks of DX12Device_Query_Ticks.
void DX12Device_Take_Presented_Counters(DX12FrameCounters & counters)
{
	counters = PresentedCounters;
	memset(&PresentedCounters, 0, sizeof(PresentedCounters));
}
