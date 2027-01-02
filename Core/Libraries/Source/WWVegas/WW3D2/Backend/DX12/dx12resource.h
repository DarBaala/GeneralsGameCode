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

// Direct3D 12 textures and buffers used by TextureClass, SurfaceClass, DX8VertexBufferClass and
// DX8IndexBufferClass in Direct3D 12 mode.

#pragma once

#include "WWLib/always.h"
#include "WWLib/refcount.h"
#include "WW3D2/ww3dformat.h"

#include <vector>

struct ID3D12Resource;
struct tagRECT;

// A 2D texture. The game reads and writes texels through Lock/Unlock in the texture's own
// WW3DFormat, exactly as it did with Direct3D 8 surfaces. Each level has a CPU copy while it is
// locked; the upload converts the level to the GPU format (BC1-3 for DXT, B8G8R8A8 for everything
// else) and queues the copy. An Unlock on the loader thread uploads at once. An Unlock on the main
// thread only marks the level dirty: DX12Device uploads the dirty levels once when it next records
// the queued uploads (Upload_Dirty_Levels), so a level that is locked many times between frames (the
// radar shroud, one cell per lock) is converted and copied once, as a Direct3D 8 managed texture is.
// The uploads reach the GPU at the same point in the frame as before. The CPU copy is kept after
// the upload only for textures created with keep_cpu_copy (procedural textures that are updated in
// parts, such as font pages), so a later partial lock still sees the rest of the level; until the
// upload, every lock sees the CPU copy.
//
// A cpu_only texture has no GPU resource. It backs standalone SurfaceClass objects.
//
// Render targets and depth targets (main thread only) have one level and are drawn into by the GPU:
// - A render target is stored as B8G8R8A8 whatever its WW3DFormat, has a render target view and is
//   sampled like any texture. Formats without alpha (X8R8G8B8, R5G6B5, ...) sample alpha as 1, as
//   Direct3D 8 does. Lock/Unlock work on a CPU copy that does not see what the GPU rendered; an
//   unlocked level replaces the GPU contents.
// - A depth target is a D24S8 depth stencil buffer with a depth stencil view, sampled as
//   R24_UNORM_X8_TYPELESS (depth in red). It cannot be locked.
// Both start out cleared (black with zero alpha, depth 1 and stencil 0). DX12Device tracks their
// resource state and moves them between RENDER_TARGET/DEPTH_WRITE, PIXEL_SHADER_RESOURCE and the
// copy states as they are bound as a target, sampled or copied.
//
// Lock/Unlock may be called from the texture loader thread. Everything else that touches the GPU
// resource runs on the main thread.
class DX12TextureClass : public RefCountClass
{
public:
	enum UsageType
	{
		USAGE_TEXTURE,
		USAGE_RENDER_TARGET,
		USAGE_DEPTH_TARGET,
	};

	// levels: 0 means the full mip chain down to 1x1.
	static DX12TextureClass * Create(unsigned width, unsigned height, WW3DFormat format, unsigned levels, bool keep_cpu_copy, bool cpu_only = false);
	// A render target that DX12Device::Set_Render_Target can select. Returns null for formats that
	// are not stored as B8G8R8A8 (DXT, palettized, bump map formats) or when creation fails.
	static DX12TextureClass * Create_Render_Target(unsigned width, unsigned height, WW3DFormat format);
	// A D24S8 depth stencil target for DX12Device::Set_Render_Target. Returns null when creation fails.
	static DX12TextureClass * Create_Depth_Target(unsigned width, unsigned height);

	UsageType Get_Usage() const { return Usage; }
	bool Is_Render_Target() const { return Usage == USAGE_RENDER_TARGET; }
	bool Is_Depth_Target() const { return Usage == USAGE_DEPTH_TARGET; }

	unsigned Get_Width(unsigned level = 0) const;
	unsigned Get_Height(unsigned level = 0) const;
	unsigned Get_Level_Count() const { return LevelCount; }
	// Counterpart of IDirect3DTexture8::SetLOD: the most detailed mip level that is sampled. It is
	// applied as the sampler's minimum LOD at draw time, so it can change at any time. Clamped to the
	// last level, as Direct3D 8 does.
	void Set_Min_LOD(unsigned lod) { MinLOD = (LevelCount > 0 && lod >= LevelCount) ? LevelCount - 1 : lod; }
	unsigned Get_Min_LOD() const { return MinLOD; }
	WW3DFormat Get_Format() const { return Format; }
	bool Is_CPU_Only() const { return CPUOnly; }
	// For the crash record: the file of the texture. The short name is always 20 bytes, zero terminated.
	void Set_Name(const char * name);
	const char * Get_Short_Name() const { return ShortName; }
	// True when every level keeps its CPU copy after Unlock, so a later Lock still sees its texels.
	bool Keeps_CPU_Copy() const { return KeepCPUCopy; }

	// CPU row pitch of a level in bytes. For DXT formats this is the pitch of one row of 4x4 blocks.
	unsigned Get_Pitch(unsigned level) const;
	// CPU size of a level in bytes.
	unsigned Get_Level_Size(unsigned level) const;

	// Returns a pointer to the texel (or 4x4 block) at the top left of rect, or to the level start
	// when rect is null. A level that has no CPU copy yet is zero filled. Unlock uploads the level
	// unless it was locked read only.
	void * Lock(unsigned level, int * pitch, const tagRECT * rect = nullptr, bool read_only = false);
	void Unlock(unsigned level);

	// Main thread only, used by DX12Device: uploads the levels that a main thread Unlock marked dirty
	// and are not locked now. Returns true when a dirty level is still locked, so the texture must
	// stay queued for the next call.
	bool Upload_Dirty_Levels();

	// Main thread only, used by DX12Device while recording.
	ID3D12Resource * Peek_Resource() const { return Resource; }
	unsigned Get_SRV_Slot() const { return SRVSlot; }
	unsigned Get_RTV_Slot() const { return RTVSlot; }		// render targets only
	unsigned Get_DSV_Slot() const { return DSVSlot; }		// depth targets only
	unsigned Get_State() const { return State; }			// D3D12_RESOURCE_STATES
	void Set_State(unsigned state) { State = state; }
	unsigned Get_DXGI_Format() const { return DXGIFormat; }	// DXGI_FORMAT of the shader resource view
	unsigned Get_SRV_Component_Mapping() const { return SRVComponentMapping; }	// D3D12_SHADER_4_COMPONENT_MAPPING
	// True until a render or depth target is first cleared, drawn into or uploaded to.
	bool Needs_Initial_Clear() const { return NeedsInitialClear; }
	void Set_Initialized() { NeedsInitialClear = false; }

protected:
	DX12TextureClass();
	virtual ~DX12TextureClass() override;

	bool Init(unsigned width, unsigned height, WW3DFormat format, unsigned levels, bool keep_cpu_copy, bool cpu_only);
	bool Init_Target(unsigned width, unsigned height, WW3DFormat format, UsageType usage);
	void Upload_Level(unsigned level);

	unsigned Width;
	unsigned Height;
	unsigned LevelCount;
	unsigned MinLOD;
	WW3DFormat Format;
	bool KeepCPUCopy;
	bool CPUOnly;
	std::vector<std::vector<unsigned char>> LevelData;
	std::vector<unsigned char> LevelLockedReadOnly;
	std::vector<unsigned char> LevelLocked;		// between Lock and Unlock
	std::vector<unsigned char> LevelDirty;		// unlocked on the main thread and not uploaded yet
	bool QueuedForUpload;						// in DX12Device's dirty texture list (holds a reference)

	UsageType Usage;
	ID3D12Resource * Resource;
	unsigned SRVSlot;
	unsigned RTVSlot;
	unsigned DSVSlot;
	unsigned State;
	unsigned DXGIFormat;
	unsigned SRVComponentMapping;
	bool NeedsInitialClear;
	char ShortName[20];							// last: only for the crash record
};

// A vertex or index buffer.
//
// A static buffer lives in an upload heap and stays mapped, so Lock returns a pointer into GPU
// visible memory directly. The GPU may still draw from that memory when the buffer is locked again,
// and without a lock flag nothing tells the caller. Such a lock moves the buffer to other memory first,
// and from then on the buffer works through a CPU shadow copy, because upload memory is slow to read.
//
// A dynamic buffer is backed by per-frame memory from DX12Device::Allocate_Frame_Memory. Lock
// returns a pointer into a CPU shadow copy and Unlock copies the locked range into frame memory. A
// discard lock moves the buffer to fresh frame memory first (as with D3DLOCK_DISCARD); a non-discard
// lock writes into the current memory (D3DLOCK_NOOVERWRITE). Frame memory is only valid for the
// frame it was allocated in, so a buffer that is locked or drawn in a later frame is moved to fresh
// memory and refilled from the shadow copy; Get_GPU_Address never returns an earlier frame's memory.
//
// Main thread only.
class DX12BufferClass : public RefCountClass
{
public:
	DX12BufferClass(unsigned size, bool dynamic);

	unsigned Get_Size() const { return Size; }
	bool Is_Dynamic() const { return Dynamic; }

	void * Lock(unsigned offset, unsigned size, bool discard);
	void Unlock();

	// GPU address of the start of the buffer's current memory.
	unsigned long long Get_GPU_Address() const;

	// CPU visible contents of the whole buffer: the mapped upload memory of a static buffer (write
	// combined, so read sparingly) or the shadow copy of a dynamic one.
	const unsigned char * Peek_CPU_Data() const { return Shadow ? Shadow : CPUAddress; }

protected:
	virtual ~DX12BufferClass() override;

	void Move_To_Frame_Memory(bool copy_shadow) const;
	void Move_To_Idle_Memory();
	bool Move_To_Rest_Memory() const;
	void Leave_Rest_Memory();

	unsigned Size;
	bool Dynamic;
	mutable ID3D12Resource * Resource;	// dynamic: only while the buffer is at rest, see Move_To_Rest_Memory
	mutable unsigned char * CPUAddress;
	mutable unsigned long long GPUAddress;
	mutable unsigned long long FrameNumber;	// dynamic: frame of the memory; static: frame of the last draw since it moved
	unsigned char * Shadow;		// dynamic buffers, and static ones that were locked while the GPU may have used them
	unsigned LockOffset;
	unsigned LockSize;
	mutable unsigned UnchangedFrames;	// dynamic: frames drawn since the last lock
};
