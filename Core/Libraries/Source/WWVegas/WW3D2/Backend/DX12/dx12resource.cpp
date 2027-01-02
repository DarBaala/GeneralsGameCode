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

#include "WW3D2/Backend/DX12/dx12resource.h"
#include "WW3D2/Backend/DX12/dx12device.h"
#include "WWDebug/wwdebug.h"

#include <d3d12.h>
#include <atomic>
#include <cstdint>
#include <cstring>
#include <mutex>

// Implemented in dx12device.cpp: writes a 2D texture SRV into the given slot of the shader visible
// CBV/SRV heap, and render target and depth stencil views into the slots of their CPU heaps.
extern void DX12Device_Write_SRV(unsigned slot, ID3D12Resource * resource, unsigned dxgi_format, unsigned mip_levels, unsigned component_mapping);
extern void DX12Device_Write_RTV(unsigned slot, ID3D12Resource * resource);
extern void DX12Device_Write_DSV(unsigned slot, ID3D12Resource * resource);

namespace
{

// Lock/Unlock may run on the loader thread. The header has no room for a lock per texture, so
// textures share a small set of striped locks keyed on their address. Each lock is held only
// inside Lock() and Unlock(), never between them.
enum { TEXTURE_LOCK_COUNT = 32 };
std::mutex TextureLocks[TEXTURE_LOCK_COUNT];

std::mutex & Get_Texture_Lock(const void * texture)
{
	return TextureLocks[(reinterpret_cast<uintptr_t>(texture) >> 4) % TEXTURE_LOCK_COUNT];
}

bool Is_Block_Format(WW3DFormat format)
{
	switch (format) {
	case WW3D_FORMAT_DXT1:
	case WW3D_FORMAT_DXT2:
	case WW3D_FORMAT_DXT3:
	case WW3D_FORMAT_DXT4:
	case WW3D_FORMAT_DXT5:
		return true;
	default:
		return false;
	}
}

// Bytes per pixel, or bytes per 4x4 block for DXT formats. Zero for formats that cannot be stored.
unsigned Get_Element_Size(WW3DFormat format)
{
	switch (format) {
	case WW3D_FORMAT_DXT1:
		return 8;
	case WW3D_FORMAT_DXT2:
	case WW3D_FORMAT_DXT3:
	case WW3D_FORMAT_DXT4:
	case WW3D_FORMAT_DXT5:
		return 16;
	case WW3D_FORMAT_A8R8G8B8:
	case WW3D_FORMAT_X8R8G8B8:
	case WW3D_FORMAT_X8L8V8U8:
		return 4;
	case WW3D_FORMAT_R8G8B8:
		return 3;
	case WW3D_FORMAT_R5G6B5:
	case WW3D_FORMAT_X1R5G5B5:
	case WW3D_FORMAT_A1R5G5B5:
	case WW3D_FORMAT_A4R4G4B4:
	case WW3D_FORMAT_A8R3G3B2:
	case WW3D_FORMAT_X4R4G4B4:
	case WW3D_FORMAT_A8P8:
	case WW3D_FORMAT_A8L8:
	case WW3D_FORMAT_U8V8:
	case WW3D_FORMAT_L6V5U5:
		return 2;
	case WW3D_FORMAT_R3G3B2:
	case WW3D_FORMAT_A8:
	case WW3D_FORMAT_P8:
	case WW3D_FORMAT_L8:
	case WW3D_FORMAT_A4L4:
		return 1;
	default:
		return 0;
	}
}

DXGI_FORMAT Get_GPU_Format(WW3DFormat format)
{
	switch (format) {
	case WW3D_FORMAT_DXT1:
		return DXGI_FORMAT_BC1_UNORM;
	case WW3D_FORMAT_DXT2:
	case WW3D_FORMAT_DXT3:
		return DXGI_FORMAT_BC2_UNORM;
	case WW3D_FORMAT_DXT4:
	case WW3D_FORMAT_DXT5:
		return DXGI_FORMAT_BC3_UNORM;
	default:
		return DXGI_FORMAT_B8G8R8A8_UNORM;
	}
}

unsigned Expand2(unsigned v) { return v * 85; }
unsigned Expand3(unsigned v) { return (v << 5) | (v << 2) | (v >> 1); }
unsigned Expand4(unsigned v) { return v * 17; }
unsigned Expand5(unsigned v) { return (v << 3) | (v >> 2); }
unsigned Expand6(unsigned v) { return (v << 2) | (v >> 4); }

unsigned Make_BGRA(unsigned a, unsigned r, unsigned g, unsigned b)
{
	return (a << 24) | (r << 16) | (g << 8) | b;
}

// Converts one row of count texels to B8G8R8A8 (little endian 0xAARRGGBB).
void Convert_Row(unsigned * dst, const unsigned char * src, unsigned count, WW3DFormat format)
{
	switch (format) {
	case WW3D_FORMAT_A8R8G8B8:
		memcpy(dst, src, count * 4);
		break;
	case WW3D_FORMAT_X8R8G8B8:
		for (unsigned i = 0; i < count; ++i, src += 4) {
			dst[i] = Make_BGRA(255, src[2], src[1], src[0]);
		}
		break;
	case WW3D_FORMAT_R8G8B8:
		for (unsigned i = 0; i < count; ++i, src += 3) {
			dst[i] = Make_BGRA(255, src[2], src[1], src[0]);
		}
		break;
	case WW3D_FORMAT_R5G6B5:
		for (unsigned i = 0; i < count; ++i, src += 2) {
			const unsigned v = src[0] | (src[1] << 8);
			dst[i] = Make_BGRA(255, Expand5((v >> 11) & 0x1F), Expand6((v >> 5) & 0x3F), Expand5(v & 0x1F));
		}
		break;
	case WW3D_FORMAT_X1R5G5B5:
	case WW3D_FORMAT_A1R5G5B5:
		for (unsigned i = 0; i < count; ++i, src += 2) {
			const unsigned v = src[0] | (src[1] << 8);
			const unsigned a = (format == WW3D_FORMAT_X1R5G5B5 || (v & 0x8000)) ? 255 : 0;
			dst[i] = Make_BGRA(a, Expand5((v >> 10) & 0x1F), Expand5((v >> 5) & 0x1F), Expand5(v & 0x1F));
		}
		break;
	case WW3D_FORMAT_A4R4G4B4:
	case WW3D_FORMAT_X4R4G4B4:
		for (unsigned i = 0; i < count; ++i, src += 2) {
			const unsigned v = src[0] | (src[1] << 8);
			const unsigned a = (format == WW3D_FORMAT_X4R4G4B4) ? 255 : Expand4((v >> 12) & 0xF);
			dst[i] = Make_BGRA(a, Expand4((v >> 8) & 0xF), Expand4((v >> 4) & 0xF), Expand4(v & 0xF));
		}
		break;
	case WW3D_FORMAT_R3G3B2:
		for (unsigned i = 0; i < count; ++i, ++src) {
			const unsigned v = src[0];
			dst[i] = Make_BGRA(255, Expand3((v >> 5) & 0x7), Expand3((v >> 2) & 0x7), Expand2(v & 0x3));
		}
		break;
	case WW3D_FORMAT_A8R3G3B2:
		for (unsigned i = 0; i < count; ++i, src += 2) {
			const unsigned v = src[0];
			dst[i] = Make_BGRA(src[1], Expand3((v >> 5) & 0x7), Expand3((v >> 2) & 0x7), Expand2(v & 0x3));
		}
		break;
	case WW3D_FORMAT_A8:
		for (unsigned i = 0; i < count; ++i, ++src) {
			dst[i] = Make_BGRA(src[0], 0, 0, 0);
		}
		break;
	case WW3D_FORMAT_L8:
		for (unsigned i = 0; i < count; ++i, ++src) {
			dst[i] = Make_BGRA(255, src[0], src[0], src[0]);
		}
		break;
	case WW3D_FORMAT_A8L8:
		for (unsigned i = 0; i < count; ++i, src += 2) {
			dst[i] = Make_BGRA(src[1], src[0], src[0], src[0]);
		}
		break;
	case WW3D_FORMAT_A4L4:
		for (unsigned i = 0; i < count; ++i, ++src) {
			const unsigned l = Expand4(src[0] & 0xF);
			dst[i] = Make_BGRA(Expand4(src[0] >> 4), l, l, l);
		}
		break;
	default:
		// Palettized and bump map formats are not supported.
		memset(dst, 0, count * 4);
		break;
	}
}

unsigned Get_Full_Level_Count(unsigned width, unsigned height)
{
	unsigned size = (width > height) ? width : height;
	unsigned levels = 1;
	while (size > 1) {
		size >>= 1;
		++levels;
	}
	return levels;
}

// Direct3D 12 requires the top level of a block compressed texture to be a multiple of 4. The
// rounded resource has the same number of blocks per level as the requested size.
void Build_Texture_Desc(D3D12_RESOURCE_DESC & desc, unsigned width, unsigned height, unsigned levels, WW3DFormat format)
{
	if (Is_Block_Format(format)) {
		width = (width + 3) & ~3u;
		height = (height + 3) & ~3u;
	}

	memset(&desc, 0, sizeof(desc));
	desc.Dimension = D3D12_RESOURCE_DIMENSION_TEXTURE2D;
	desc.Alignment = 0;
	desc.Width = width;
	desc.Height = height;
	desc.DepthOrArraySize = 1;
	desc.MipLevels = (UINT16)levels;
	desc.Format = Get_GPU_Format(format);
	desc.SampleDesc.Count = 1;
	desc.SampleDesc.Quality = 0;
	desc.Layout = D3D12_TEXTURE_LAYOUT_UNKNOWN;
	desc.Flags = D3D12_RESOURCE_FLAG_NONE;
}

void Build_Buffer_Desc(D3D12_RESOURCE_DESC & desc, unsigned size)
{
	memset(&desc, 0, sizeof(desc));
	desc.Dimension = D3D12_RESOURCE_DIMENSION_BUFFER;
	desc.Alignment = 0;
	desc.Width = size;
	desc.Height = 1;
	desc.DepthOrArraySize = 1;
	desc.MipLevels = 1;
	desc.Format = DXGI_FORMAT_UNKNOWN;
	desc.SampleDesc.Count = 1;
	desc.SampleDesc.Quality = 0;
	desc.Layout = D3D12_TEXTURE_LAYOUT_ROW_MAJOR;
	desc.Flags = D3D12_RESOURCE_FLAG_NONE;
}

ID3D12Resource * Create_Upload_Buffer(ID3D12Device * device, unsigned long long size, bool video_memory = false)
{
	D3D12_HEAP_PROPERTIES heap;
	memset(&heap, 0, sizeof(heap));
	heap.Type = video_memory ? (D3D12_HEAP_TYPE)DX12_HEAP_TYPE_GPU_UPLOAD : D3D12_HEAP_TYPE_UPLOAD;
	heap.CPUPageProperty = D3D12_CPU_PAGE_PROPERTY_UNKNOWN;
	heap.MemoryPoolPreference = D3D12_MEMORY_POOL_UNKNOWN;
	heap.CreationNodeMask = 1;
	heap.VisibleNodeMask = 1;

	D3D12_RESOURCE_DESC desc;
	Build_Buffer_Desc(desc, (unsigned)size);

	ID3D12Resource * resource = nullptr;
	HRESULT hr = device->CreateCommittedResource(&heap, D3D12_HEAP_FLAG_NONE, &desc,
		D3D12_RESOURCE_STATE_GENERIC_READ, nullptr, __uuidof(ID3D12Resource), (void **)&resource);
	if (FAILED(hr)) {
		if (video_memory) {
			return nullptr;
		}
		WWDEBUG_SAY(("DX12: failed to create upload buffer of %u bytes (0x%08X)", (unsigned)size, (unsigned)hr));
		return nullptr;
	}
	return resource;
}

// Memory for vertices and indices that stay the same for many frames. The graphics card reads them in every pass, so they
// lie in its own memory where the processor can write to it (resizable BAR), otherwise in system memory as before.
ID3D12Resource * Get_Geometry_Buffer(ID3D12Device * device, unsigned long long size, bool pooled, bool & video_memory)
{
	static std::atomic<bool> supported(true);
	const unsigned long long rounded = pooled ? DX12Device::Round_Upload_Size(size) : size;

	video_memory = supported.load();
	if (video_memory) {
		ID3D12Resource * resource = pooled ? DX12Device::Acquire_Upload_Buffer(size, true) : nullptr;
		if (resource == nullptr) {
			resource = Create_Upload_Buffer(device, rounded, true);
		}
		if (resource) {
			return resource;
		}
		video_memory = false;
		supported = false;
	}
	ID3D12Resource * resource = pooled ? DX12Device::Acquire_Upload_Buffer(size) : nullptr;
	return resource ? resource : Create_Upload_Buffer(device, rounded);
}

} // namespace

// ----------------------------------------------------------------------------
// DX12TextureClass
// ----------------------------------------------------------------------------

DX12TextureClass * DX12TextureClass::Create(unsigned width, unsigned height, WW3DFormat format, unsigned levels, bool keep_cpu_copy, bool cpu_only)
{
	DX12TextureClass * texture = new DX12TextureClass;
	if (!texture->Init(width, height, format, levels, keep_cpu_copy, cpu_only)) {
		texture->Release_Ref();
		return nullptr;
	}
	return texture;
}

DX12TextureClass * DX12TextureClass::Create_Render_Target(unsigned width, unsigned height, WW3DFormat format)
{
	DX12TextureClass * texture = new DX12TextureClass;
	if (!texture->Init_Target(width, height, format, USAGE_RENDER_TARGET)) {
		texture->Release_Ref();
		return nullptr;
	}
	return texture;
}

DX12TextureClass * DX12TextureClass::Create_Depth_Target(unsigned width, unsigned height)
{
	DX12TextureClass * texture = new DX12TextureClass;
	if (!texture->Init_Target(width, height, WW3D_FORMAT_UNKNOWN, USAGE_DEPTH_TARGET)) {
		texture->Release_Ref();
		return nullptr;
	}
	return texture;
}

DX12TextureClass::DX12TextureClass() :
	Width(0),
	Height(0),
	LevelCount(0),
	MinLOD(0),
	Format(WW3D_FORMAT_UNKNOWN),
	KeepCPUCopy(false),
	CPUOnly(false),
	Usage(USAGE_TEXTURE),
	Resource(nullptr),
	SRVSlot(0),
	RTVSlot(0),
	DSVSlot(0),
	State(D3D12_RESOURCE_STATE_COMMON),
	DXGIFormat(DXGI_FORMAT_UNKNOWN),
	SRVComponentMapping(D3D12_DEFAULT_SHADER_4_COMPONENT_MAPPING),
	NeedsInitialClear(false),
	QueuedForUpload(false)
{
	memset(ShortName, 0, sizeof(ShortName));
}

// The first name stays: the same texture can stand for many (the missing one).
void DX12TextureClass::Set_Name(const char * name)
{
	if (!DX12Device_Trail_On || name == nullptr || name[0] == '\0' || ShortName[0] != '\0')
	{
		return;
	}
	// Only the file: a path could hold the name of a user.
	for (const char * c = name; *c; ++c)
	{
		if (*c == '\\' || *c == '/')
		{
			name = c + 1;
		}
	}
	strncpy(ShortName, name, sizeof(ShortName) - 1);
	if (Resource)
	{
		wchar_t wide[64];
		unsigned i = 0;
		for (; name[i] != '\0' && i + 1 < sizeof(wide) / sizeof(wide[0]); ++i)
		{
			wide[i] = (unsigned char)name[i];
		}
		wide[i] = L'\0';
		Resource->SetName(wide);
	}
}

DX12TextureClass::~DX12TextureClass()
{
	if (Resource) {
		if (!DX12Device::Is_Active()) {
			Resource->Release();
		} else if (Usage == USAGE_TEXTURE && Format == WW3D_FORMAT_A4R4G4B4 && LevelCount == 1) {
			DX12Device::Recycle_Text_Texture(Resource, Width, Height, State);
		} else {
			DX12Device::Release_When_Idle(Resource);
		}
		Resource = nullptr;
	}
	if (SRVSlot != 0) {
		if (DX12Device::Is_Active()) {
			DX12Device::Free_SRV_Slot(SRVSlot);
		}
		SRVSlot = 0;
	}
	// Render target and depth stencil views are read when a command is recorded, so their slots can
	// be reused right away.
	if (RTVSlot != 0) {
		if (DX12Device::Is_Active()) {
			DX12Device::Free_RTV_Slot(RTVSlot);
		}
		RTVSlot = 0;
	}
	if (DSVSlot != 0) {
		if (DX12Device::Is_Active()) {
			DX12Device::Free_DSV_Slot(DSVSlot);
		}
		DSVSlot = 0;
	}
}

bool DX12TextureClass::Init(unsigned width, unsigned height, WW3DFormat format, unsigned levels, bool keep_cpu_copy, bool cpu_only)
{
	if (width == 0 || height == 0 || Get_Element_Size(format) == 0) {
		WWDEBUG_SAY(("DX12: unsupported texture %ux%u format %d", width, height, (int)format));
		return false;
	}

	const unsigned full_levels = Get_Full_Level_Count(width, height);
	if (levels == 0 || levels > full_levels) {
		levels = full_levels;
	}

	Width = width;
	Height = height;
	LevelCount = levels;
	Format = format;
	CPUOnly = cpu_only;
	// A cpu_only texture has nowhere else to keep its texels.
	KeepCPUCopy = keep_cpu_copy || cpu_only;
	DXGIFormat = Get_GPU_Format(format);
	LevelData.resize(LevelCount);
	LevelLockedReadOnly.assign(LevelCount, 0);
	LevelLocked.assign(LevelCount, 0);
	LevelDirty.assign(LevelCount, 0);

	if (CPUOnly) {
		return true;
	}

	ID3D12Device * device = DX12Device::Get_D3D12_Device();
	if (device == nullptr) {
		return false;
	}
	DX12StatsScope stats_scope(DX12Device_Counters.TextureCreateTicks);

	D3D12_HEAP_PROPERTIES heap;
	memset(&heap, 0, sizeof(heap));
	heap.Type = D3D12_HEAP_TYPE_DEFAULT;
	heap.CPUPageProperty = D3D12_CPU_PAGE_PROPERTY_UNKNOWN;
	heap.MemoryPoolPreference = D3D12_MEMORY_POOL_UNKNOWN;
	heap.CreationNodeMask = 1;
	heap.VisibleNodeMask = 1;

	D3D12_RESOURCE_DESC desc;
	Build_Texture_Desc(desc, Width, Height, LevelCount, Format);

	State = D3D12_RESOURCE_STATE_COPY_DEST;
	if (Format == WW3D_FORMAT_A4R4G4B4 && LevelCount == 1) {
		Resource = DX12Device::Acquire_Text_Texture(Width, Height, State);
	}
	HRESULT hr = S_OK;
	if (Resource == nullptr) {
		hr = device->CreateCommittedResource(&heap, D3D12_HEAP_FLAG_NONE, &desc,
			D3D12_RESOURCE_STATE_COPY_DEST, nullptr, __uuidof(ID3D12Resource), (void **)&Resource);
	}
	if (FAILED(hr)) {
		WWDEBUG_SAY(("DX12: failed to create texture %ux%u format %d levels %u (0x%08X)", Width, Height, (int)Format, LevelCount, (unsigned)hr));
		DX12Device::Report_Failure("CreateCommittedResource (texture)", hr);
		Resource = nullptr;
		return false;
	}

	// Slot 0 holds the white texture, so 0 means no slot was available.
	SRVSlot = DX12Device::Allocate_SRV_Slot();
	if (SRVSlot == 0) {
		WWDEBUG_SAY(("DX12: out of SRV slots"));
		return false;
	}
	DX12Device_Write_SRV(SRVSlot, Resource, DXGIFormat, LevelCount, SRVComponentMapping);
	return true;
}

// Main thread only.
bool DX12TextureClass::Init_Target(unsigned width, unsigned height, WW3DFormat format, UsageType usage)
{
	const bool depth = (usage == USAGE_DEPTH_TARGET);
	if (width == 0 || height == 0 || width > D3D12_REQ_TEXTURE2D_U_OR_V_DIMENSION || height > D3D12_REQ_TEXTURE2D_U_OR_V_DIMENSION) {
		WWDEBUG_SAY(("DX12: unsupported %s target size %ux%u", depth ? "depth" : "render", width, height));
		return false;
	}
	if (!depth && (Is_Block_Format(format) || Get_Element_Size(format) == 0)) {
		WWDEBUG_SAY(("DX12: unsupported render target format %d", (int)format));
		return false;
	}

	ID3D12Device * device = DX12Device::Get_D3D12_Device();
	if (device == nullptr) {
		return false;
	}
	DX12StatsScope stats_scope(DX12Device_Counters.TextureCreateTicks);

	Width = width;
	Height = height;
	LevelCount = 1;
	Format = depth ? WW3D_FORMAT_UNKNOWN : format;
	Usage = usage;
	CPUOnly = false;
	KeepCPUCopy = false;
	LevelData.resize(LevelCount);
	LevelLockedReadOnly.assign(LevelCount, 0);
	LevelLocked.assign(LevelCount, 0);
	LevelDirty.assign(LevelCount, 0);

	D3D12_HEAP_PROPERTIES heap;
	memset(&heap, 0, sizeof(heap));
	heap.Type = D3D12_HEAP_TYPE_DEFAULT;
	heap.CPUPageProperty = D3D12_CPU_PAGE_PROPERTY_UNKNOWN;
	heap.MemoryPoolPreference = D3D12_MEMORY_POOL_UNKNOWN;
	heap.CreationNodeMask = 1;
	heap.VisibleNodeMask = 1;

	D3D12_RESOURCE_DESC desc;
	memset(&desc, 0, sizeof(desc));
	desc.Dimension = D3D12_RESOURCE_DIMENSION_TEXTURE2D;
	desc.Alignment = 0;
	desc.Width = width;
	desc.Height = height;
	desc.DepthOrArraySize = 1;
	desc.MipLevels = 1;
	desc.SampleDesc.Count = 1;
	desc.SampleDesc.Quality = 0;
	desc.Layout = D3D12_TEXTURE_LAYOUT_UNKNOWN;

	D3D12_CLEAR_VALUE clear;
	memset(&clear, 0, sizeof(clear));
	const D3D12_CLEAR_VALUE * optimized_clear = nullptr;
	D3D12_RESOURCE_STATES initial_state;
	if (depth) {
		// Typeless so that it can be both a depth stencil view and a shader resource view.
		desc.Format = DXGI_FORMAT_R24G8_TYPELESS;
		desc.Flags = D3D12_RESOURCE_FLAG_ALLOW_DEPTH_STENCIL;
		clear.Format = DXGI_FORMAT_D24_UNORM_S8_UINT;
		clear.DepthStencil.Depth = 1.0f;
		clear.DepthStencil.Stencil = 0;
		optimized_clear = &clear;
		initial_state = D3D12_RESOURCE_STATE_DEPTH_WRITE;
		DXGIFormat = DXGI_FORMAT_R24_UNORM_X8_TYPELESS;
	} else {
		// The game clears render targets to many colors, so there is no optimized clear value.
		desc.Format = DXGI_FORMAT_B8G8R8A8_UNORM;
		desc.Flags = D3D12_RESOURCE_FLAG_ALLOW_RENDER_TARGET;
		initial_state = D3D12_RESOURCE_STATE_RENDER_TARGET;
		DXGIFormat = DXGI_FORMAT_B8G8R8A8_UNORM;
		// Direct3D 8 reads alpha as 1 from formats without alpha.
		if (!::Has_Alpha(format)) {
			SRVComponentMapping = D3D12_ENCODE_SHADER_4_COMPONENT_MAPPING(
				D3D12_SHADER_COMPONENT_MAPPING_FROM_MEMORY_COMPONENT_0,
				D3D12_SHADER_COMPONENT_MAPPING_FROM_MEMORY_COMPONENT_1,
				D3D12_SHADER_COMPONENT_MAPPING_FROM_MEMORY_COMPONENT_2,
				D3D12_SHADER_COMPONENT_MAPPING_FORCE_VALUE_1);
		}
	}

	HRESULT hr = device->CreateCommittedResource(&heap, D3D12_HEAP_FLAG_NONE, &desc,
		initial_state, optimized_clear, __uuidof(ID3D12Resource), (void **)&Resource);
	if (FAILED(hr)) {
		WWDEBUG_SAY(("DX12: failed to create %s target %ux%u (0x%08X)", depth ? "depth" : "render", width, height, (unsigned)hr));
		DX12Device::Report_Failure("CreateCommittedResource (target)", hr);
		Resource = nullptr;
		return false;
	}
	State = initial_state;
	NeedsInitialClear = true;

	SRVSlot = DX12Device::Allocate_SRV_Slot();
	if (SRVSlot == 0) {
		WWDEBUG_SAY(("DX12: out of SRV slots"));
		return false;
	}
	DX12Device_Write_SRV(SRVSlot, Resource, DXGIFormat, 1, SRVComponentMapping);

	if (depth) {
		DSVSlot = DX12Device::Allocate_DSV_Slot();
		if (DSVSlot == 0) {
			return false;
		}
		DX12Device_Write_DSV(DSVSlot, Resource);
	} else {
		RTVSlot = DX12Device::Allocate_RTV_Slot();
		if (RTVSlot == 0) {
			return false;
		}
		DX12Device_Write_RTV(RTVSlot, Resource);
	}
	return true;
}

unsigned DX12TextureClass::Get_Width(unsigned level) const
{
	const unsigned w = Width >> level;
	return w ? w : 1;
}

unsigned DX12TextureClass::Get_Height(unsigned level) const
{
	const unsigned h = Height >> level;
	return h ? h : 1;
}

unsigned DX12TextureClass::Get_Pitch(unsigned level) const
{
	const unsigned w = Get_Width(level);
	if (Is_Block_Format(Format)) {
		return ((w + 3) / 4) * Get_Element_Size(Format);
	}
	return w * Get_Element_Size(Format);
}

unsigned DX12TextureClass::Get_Level_Size(unsigned level) const
{
	const unsigned h = Get_Height(level);
	const unsigned rows = Is_Block_Format(Format) ? (h + 3) / 4 : h;
	return Get_Pitch(level) * rows;
}

void * DX12TextureClass::Lock(unsigned level, int * pitch, const tagRECT * rect, bool read_only)
{
	WWASSERT(level < LevelCount);
	if (level >= LevelCount || Usage == USAGE_DEPTH_TARGET) {
		return nullptr;
	}

	std::lock_guard<std::mutex> guard(Get_Texture_Lock(this));

	std::vector<unsigned char> & data = LevelData[level];
	if (data.empty()) {
		data.assign(Get_Level_Size(level), 0);
	}
	// A second lock of a locked level (Direct3D 8 allows none) keeps the first one's mode.
	if (!LevelLocked[level]) {
		LevelLockedReadOnly[level] = read_only ? 1 : 0;
	}
	LevelLocked[level] = 1;

	const unsigned level_pitch = Get_Pitch(level);
	if (pitch) {
		*pitch = (int)level_pitch;
	}

	unsigned char * ptr = data.data();
	if (rect) {
		const RECT * r = reinterpret_cast<const RECT *>(rect);
		const unsigned block = Is_Block_Format(Format) ? 4 : 1;
		ptr += (r->top / block) * level_pitch + (r->left / block) * Get_Element_Size(Format);
	}
	return ptr;
}

void DX12TextureClass::Unlock(unsigned level)
{
	WWASSERT(level < LevelCount);
	if (level >= LevelCount || Usage == USAGE_DEPTH_TARGET) {
		return;
	}

	bool queue = false;
	{
		std::lock_guard<std::mutex> guard(Get_Texture_Lock(this));

		if (!LevelLockedReadOnly[level] && !CPUOnly && !LevelData[level].empty()) {
			if (DX12Device_Is_Main_Thread()) {
				// Uploaded with the other dirty levels when the device next records uploads.
				LevelDirty[level] = 1;
				if (!QueuedForUpload) {
					QueuedForUpload = true;
					queue = true;
				}
			} else {
				Upload_Level(level);
			}
		}
		LevelLockedReadOnly[level] = 0;
		LevelLocked[level] = 0;

		// A dirty level keeps its CPU copy until it is uploaded.
		if (!KeepCPUCopy && !LevelDirty[level]) {
			std::vector<unsigned char>().swap(LevelData[level]);
		}
	}
	if (queue) {
		DX12Device::Queue_Dirty_Texture(this);
	}
}

bool DX12TextureClass::Upload_Dirty_Levels()
{
	std::lock_guard<std::mutex> guard(Get_Texture_Lock(this));

	bool still_dirty = false;
	for (unsigned level = 0; level < LevelCount; ++level) {
		if (!LevelDirty[level]) {
			continue;
		}
		if (LevelLocked[level]) {
			// Uploaded after its Unlock instead.
			still_dirty = true;
			continue;
		}
		if (!LevelData[level].empty()) {
			Upload_Level(level);
		}
		LevelDirty[level] = 0;
		if (!KeepCPUCopy) {
			std::vector<unsigned char>().swap(LevelData[level]);
		}
	}
	QueuedForUpload = still_dirty;
	return still_dirty;
}

// Converts the CPU copy of a level into the GPU layout and queues the copy. Called with the
// texture lock held.
void DX12TextureClass::Upload_Level(unsigned level)
{
	ID3D12Device * device = DX12Device::Get_D3D12_Device();
	if (device == nullptr || Resource == nullptr) {
		return;
	}
	DX12StatsScope stats_scope(DX12Device_Counters.TextureUploadTicks);

	D3D12_RESOURCE_DESC desc;
	Build_Texture_Desc(desc, Width, Height, LevelCount, Format);

	D3D12_PLACED_SUBRESOURCE_FOOTPRINT footprint;
	UINT num_rows = 0;
	UINT64 row_size = 0;
	UINT64 total_bytes = 0;
	device->GetCopyableFootprints(&desc, level, 1, 0, &footprint, &num_rows, &row_size, &total_bytes);
	if (total_bytes == 0 || total_bytes == ~0ull) {
		return;
	}

	ID3D12Resource * upload = DX12Device::Acquire_Upload_Buffer(total_bytes);
	if (upload == nullptr) {
		upload = Create_Upload_Buffer(device, DX12Device::Round_Upload_Size(total_bytes));
	}
	if (upload == nullptr) {
		return;
	}

	unsigned char * mapped = nullptr;
	D3D12_RANGE read_range = { 0, 0 };
	if (FAILED(upload->Map(0, &read_range, (void **)&mapped)) || mapped == nullptr) {
		WWDEBUG_SAY(("DX12: failed to map texture upload buffer"));
		upload->Release();
		return;
	}

	const std::vector<unsigned char> & data = LevelData[level];
	const unsigned src_pitch = Get_Pitch(level);
	const unsigned src_rows = Get_Level_Size(level) / src_pitch;
	const unsigned rows = (src_rows < num_rows) ? src_rows : (unsigned)num_rows;
	unsigned char * dst = mapped + footprint.Offset;
	const unsigned dst_pitch = footprint.Footprint.RowPitch;

	// Rows the CPU copy does not cover (only possible with the rounded DXT size) stay zero.
	if (rows < num_rows || (Is_Block_Format(Format) && src_pitch < row_size)) {
		memset(dst, 0, (size_t)dst_pitch * num_rows);
	}

	if (Is_Block_Format(Format)) {
		const unsigned copy = (src_pitch < row_size) ? src_pitch : (unsigned)row_size;
		for (unsigned y = 0; y < rows; ++y) {
			memcpy(dst + (size_t)y * dst_pitch, data.data() + (size_t)y * src_pitch, copy);
		}
	} else {
		const unsigned width = Get_Width(level);
		for (unsigned y = 0; y < rows; ++y) {
			Convert_Row(reinterpret_cast<unsigned *>(dst + (size_t)y * dst_pitch), data.data() + (size_t)y * src_pitch, width, Format);
		}
	}

	D3D12_RANGE written = { 0, (SIZE_T)total_bytes };
	upload->Unmap(0, &written);

	// Takes ownership of the upload buffer.
	DX12Device::Queue_Texture_Upload(this, level, upload);
}

// ----------------------------------------------------------------------------
// DX12BufferClass
// ----------------------------------------------------------------------------

// A dynamic buffer that was not locked for this many drawn frames is taken as unchanging.
static const unsigned REST_AFTER_FRAMES = 4;

DX12BufferClass::DX12BufferClass(unsigned size, bool dynamic) :
	Size(size),
	Dynamic(dynamic),
	Resource(nullptr),
	CPUAddress(nullptr),
	GPUAddress(0),
	FrameNumber(~0ull),
	Shadow(nullptr),
	LockOffset(0),
	LockSize(0),
	UnchangedFrames(0)
{
	const unsigned alloc_size = (Size + 3) & ~3u;

	if (Dynamic) {
		Shadow = new unsigned char[alloc_size ? alloc_size : 4];
		memset(Shadow, 0, alloc_size ? alloc_size : 4);
		return;
	}

	ID3D12Device * device = DX12Device::Get_D3D12_Device();
	if (device) {
		bool video_memory = false;
		Resource = Get_Geometry_Buffer(device, alloc_size ? alloc_size : 4, false, video_memory);
		if (video_memory) {
			// Reading from there is very slow, so locks work with a copy.
			Shadow = new unsigned char[alloc_size ? alloc_size : 4];
			memset(Shadow, 0, alloc_size ? alloc_size : 4);
		}
	}
	if (Resource) {
		D3D12_RANGE read_range = { 0, 0 };
		if (FAILED(Resource->Map(0, &read_range, (void **)&CPUAddress)) || CPUAddress == nullptr) {
			WWDEBUG_SAY(("DX12: failed to map static buffer of %u bytes", Size));
			Resource->Release();
			Resource = nullptr;
			CPUAddress = nullptr;
		} else {
			GPUAddress = Resource->GetGPUVirtualAddress();
		}
	}

	// Keep locks working without a GPU buffer; draws see a zero address.
	if (Resource == nullptr) {
		CPUAddress = new unsigned char[alloc_size ? alloc_size : 4];
	}
}

DX12BufferClass::~DX12BufferClass()
{
	if (Resource) {
		// Upload heap resources may stay mapped until they are released.
		if (DX12Device::Is_Active()) {
			DX12Device::Release_When_Idle(Resource);
		} else {
			Resource->Release();
		}
		Resource = nullptr;
	} else if (!Dynamic) {
		delete [] CPUAddress;
	}
	CPUAddress = nullptr;
	delete [] Shadow;
	Shadow = nullptr;
}

void * DX12BufferClass::Lock(unsigned offset, unsigned size, bool discard)
{
	WWASSERT(offset + size <= Size);
	DX12StatsScope stats_scope(DX12Device_Counters.BufferTicks);

	if (Dynamic) {
		Leave_Rest_Memory();
		if (discard) {
			Move_To_Frame_Memory(false);
		} else if (CPUAddress == nullptr || FrameNumber != DX12Device::Get_Frame_Number()) {
			// The old frame memory may already be reused; keep the rest of the buffer intact.
			Move_To_Frame_Memory(true);
		}
		LockOffset = offset;
		LockSize = size;
		return Shadow + offset;
	}

	if (CPUAddress == nullptr) {
		return nullptr;
	}
	if (Resource && FrameNumber != ~0ull && DX12Device::May_Frame_Be_In_Use(FrameNumber)) {
		Move_To_Idle_Memory();
	}
	if (Shadow) {
		LockOffset = offset;
		LockSize = size;
		return Shadow + offset;
	}
	return CPUAddress + offset;
}

void DX12BufferClass::Unlock()
{
	DX12StatsScope stats_scope(DX12Device_Counters.BufferTicks);
	if (Shadow) {
		if (CPUAddress && LockSize) {
			memcpy(CPUAddress + LockOffset, Shadow + LockOffset, LockSize);
			++DX12Device_Counters.BufferLockCopies;
			DX12Device_Counters.BufferLockCopyBytes += LockSize;
		}
		LockOffset = 0;
		LockSize = 0;
	}
}

unsigned long long DX12BufferClass::Get_GPU_Address() const
{
	if (Dynamic && Resource == nullptr && (CPUAddress == nullptr || FrameNumber != DX12Device::Get_Frame_Number())) {
		// Drawn in a later frame without being locked again: the memory it pointed at belongs to
		// an earlier frame and may already be reused or released.
		DX12StatsScope stats_scope(DX12Device_Counters.BufferTicks);
		if (++UnchangedFrames < REST_AFTER_FRAMES || !Move_To_Rest_Memory()) {
			Move_To_Frame_Memory(true);
		}
	}
	if (!Dynamic) {
		FrameNumber = DX12Device::Get_Frame_Number();
	}
	return GPUAddress;
}

// Dynamic buffers that are drawn unchanged for some frames (the terrain tiles of a whole map) get memory of their own,
// so their contents are not copied again in every frame. The next lock gives it back.
bool DX12BufferClass::Move_To_Rest_Memory() const
{
	ID3D12Device * device = DX12Device::Get_D3D12_Device();
	const unsigned alloc_size = (Size + 3) & ~3u;
	if (device == nullptr || Shadow == nullptr || alloc_size == 0) {
		return false;
	}
	bool video_memory = false;
	ID3D12Resource * rest = Get_Geometry_Buffer(device, alloc_size, true, video_memory);
	unsigned char * cpu = nullptr;
	D3D12_RANGE read_range = { 0, 0 };
	if (rest == nullptr || FAILED(rest->Map(0, &read_range, (void **)&cpu)) || cpu == nullptr) {
		if (rest) {
			rest->Release();
		}
		UnchangedFrames = 0;
		return false;
	}
	memcpy(cpu, Shadow, alloc_size);
	++DX12Device_Counters.BufferFullCopies;
	DX12Device_Counters.BufferFullCopyBytes += alloc_size;

	Resource = rest;
	CPUAddress = cpu;
	GPUAddress = rest->GetGPUVirtualAddress();
	return true;
}

void DX12BufferClass::Leave_Rest_Memory()
{
	UnchangedFrames = 0;
	if (Dynamic && Resource) {
		// Frames that still draw from it keep it alive.
		Resource->Unmap(0, nullptr);
		DX12Device::Recycle_Upload_Buffer(Resource);
		Resource = nullptr;
		CPUAddress = nullptr;
		GPUAddress = 0;
	}
}

// Static buffers: leaves the current memory to the frames that may still draw from it.
void DX12BufferClass::Move_To_Idle_Memory()
{
	ID3D12Device * device = DX12Device::Get_D3D12_Device();
	if (device == nullptr) {
		return;
	}
	const unsigned alloc_size = Size ? (Size + 3) & ~3u : 4;
	bool video_memory = false;
	ID3D12Resource * fresh = Get_Geometry_Buffer(device, alloc_size, true, video_memory);
	unsigned char * cpu = nullptr;
	D3D12_RANGE read_range = { 0, 0 };
	if (fresh == nullptr || FAILED(fresh->Map(0, &read_range, (void **)&cpu)) || cpu == nullptr) {
		// Better a flicker than no buffer.
		WWDEBUG_SAY(("DX12: no other memory for a static buffer of %u bytes", Size));
		if (fresh) {
			fresh->Release();
		}
		return;
	}
	if (Shadow == nullptr) {
		Shadow = new unsigned char[alloc_size];
		memcpy(Shadow, CPUAddress, alloc_size);
	}
	memcpy(cpu, Shadow, alloc_size);
	++DX12Device_Counters.BufferFullCopies;
	DX12Device_Counters.BufferFullCopyBytes += alloc_size;

	Resource->Unmap(0, nullptr);
	DX12Device::Recycle_Upload_Buffer(Resource);
	Resource = fresh;
	CPUAddress = cpu;
	GPUAddress = fresh->GetGPUVirtualAddress();
	FrameNumber = ~0ull;
}

void DX12BufferClass::Move_To_Frame_Memory(bool copy_shadow) const
{
	void * cpu = nullptr;
	unsigned long long gpu = 0;
	const unsigned alloc_size = (Size + 3) & ~3u;
	if (DX12Device::Allocate_Frame_Memory(alloc_size ? alloc_size : 4, &cpu, &gpu)) {
		CPUAddress = static_cast<unsigned char *>(cpu);
		GPUAddress = gpu;
		if (copy_shadow && Shadow) {
			memcpy(CPUAddress, Shadow, alloc_size ? alloc_size : 4);
			++DX12Device_Counters.BufferFullCopies;
			DX12Device_Counters.BufferFullCopyBytes += alloc_size ? alloc_size : 4;
		}
	} else {
		WWDEBUG_SAY(("DX12: failed to allocate %u bytes of frame memory", Size));
		CPUAddress = nullptr;
		GPUAddress = 0;
	}
	FrameNumber = DX12Device::Get_Frame_Number();
}
