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

// TheSuperHackers @feature DarBaala 01/01/2027 The trail of the graphics card: what it was drawing when Windows took it away.
//
// Every operation of a command list gets a number, and the processor keeps a short description of each. The card writes the number
// into memory, once when the operation begins (MARKER_IN) and once when everything before it is finished (MARKER_OUT); in big
// battles not for every draw. The memory belongs to the process (OpenExistingHeapFromAddress), so it can be read after the device is gone.
// The operations between the two numbers are the ones that hang or fail. This is how the breadcrumbs of Windows (DRED) work,
// but those cost more and know no names. From DRED only the page fault is used: the address and what lies or lay there.
//
// It costs speed where the card draws many hundred pictures per second, so it is off. It is on only on a computer whose card was lost
// before (CrashRecord::isDeviceTrailWanted): then DX12Device_Trail_On is set before the device starts. Off means no memory for the card,
// no DRED, no names, and one branch per draw.
//
// Included by dx12device.cpp only. Main thread, but for the two functions that describe it for the crash record.

#pragma once

enum
{
	TRAIL_ENTRIES = 16384,		// a power of two; more than two frames in flight
	TRAIL_FRAMES = 8,
	TRAIL_MEMORY = 65536,		// one allocation of VirtualAlloc
	TRAIL_MANY_DRAWS = 1000,	// a frame after one with more draws marks only every TRAIL_INTERVAL-th draw; everything else is always marked
	TRAIL_INTERVAL = 8,
};

struct TrailEntry
{
	const char * Pass;			// literals
	const char * What;			// null for a draw
	unsigned Count;				// vertices or indices of a draw
	unsigned short Width, Height;	// of the first texture
	short GameVS, GamePS;		// game shaders, -1 for the generated ones
	unsigned FVF;
	bool Test, Blend, ToTexture;
	bool Marked;
	char Texture[20];
	char Object[28];
};

struct TrailFrame
{
	unsigned long long Frame;
	unsigned First;
};

TrailEntry TrailEntries[TRAIL_ENTRIES];
TrailFrame TrailFrames[TRAIL_FRAMES];
unsigned TrailFrameCount = 0;
unsigned TrailNumber = 0;			// of the last operation recorded
unsigned TrailSubmitted = 0;		// of the last operation given to the card
unsigned TrailInterval = 1;
const char * TrailPass = "";
volatile unsigned * TrailMemory = nullptr;	// [0] begun, [1] finished
UINT64 TrailGPU = 0;
ComPtr<ID3D12Heap> TrailHeap;
ComPtr<ID3D12Resource> TrailBuffer;
ComPtr<ID3D12GraphicsCommandList2> TrailList;
ComPtr<ID3D12GraphicsCommandList2> TrailUploadList;

// Before the device is created. The list of the memory blocks costs the card nothing.
void Enable_Page_Fault_Report()
{
	if (!DX12Device_Trail_On)
	{
		return;
	}
	ComPtr<ID3D12DeviceRemovedExtendedDataSettings> settings;
	if (D3D12GetDebugInterfaceFunc && SUCCEEDED(D3D12GetDebugInterfaceFunc(IID_PPV_ARGS(&settings))))
	{
		settings->SetPageFaultEnablement(D3D12_DRED_ENABLEMENT_FORCED_ON);
	}
}

// No list, no marks: the two go together, a mark without the memory would be a fault of its own. The numbers stay readable.
void Release_Trail()
{
	TrailBuffer.Reset();
	TrailHeap.Reset();
	TrailList.Reset();
	TrailUploadList.Reset();
}

// Without the trail (an old Windows, a driver without it) the game draws as before.
void Create_Trail()
{
	if (!DX12Device_Trail_On)
	{
		return;
	}
	D3D12_FEATURE_DATA_D3D12_OPTIONS3 options3;
	memset(&options3, 0, sizeof(options3));
	D3D12_FEATURE_DATA_EXISTING_HEAPS existing;
	memset(&existing, 0, sizeof(existing));
	ComPtr<ID3D12Device3> device3;
	if (FAILED(D3D->CheckFeatureSupport(D3D12_FEATURE_D3D12_OPTIONS3, &options3, sizeof(options3)))
		|| !(options3.WriteBufferImmediateSupportFlags & D3D12_COMMAND_LIST_SUPPORT_FLAG_DIRECT)
		|| FAILED(D3D->CheckFeatureSupport(D3D12_FEATURE_EXISTING_HEAPS, &existing, sizeof(existing))) || !existing.Supported
		|| FAILED(D3D.As(&device3)) || FAILED(CommandList.As(&TrailList)) || FAILED(UploadList.As(&TrailUploadList)))
	{
		Release_Trail();
		return;
	}
	if (TrailMemory == nullptr)
	{
		// Never freed: the crash record reads it at any time.
		TrailMemory = (volatile unsigned *)VirtualAlloc(nullptr, TRAIL_MEMORY, MEM_RESERVE | MEM_COMMIT, PAGE_READWRITE);
	}
	D3D12_RESOURCE_DESC desc;
	memset(&desc, 0, sizeof(desc));
	desc.Dimension = D3D12_RESOURCE_DIMENSION_BUFFER;
	desc.Width = TRAIL_MEMORY;
	desc.Height = 1;
	desc.DepthOrArraySize = 1;
	desc.MipLevels = 1;
	desc.SampleDesc.Count = 1;
	desc.Layout = D3D12_TEXTURE_LAYOUT_ROW_MAJOR;
	desc.Flags = D3D12_RESOURCE_FLAG_ALLOW_CROSS_ADAPTER;	// the heap has the flag for it
	if (TrailMemory == nullptr || FAILED(device3->OpenExistingHeapFromAddress((const void *)TrailMemory, IID_PPV_ARGS(&TrailHeap)))
		|| FAILED(D3D->CreatePlacedResource(TrailHeap.Get(), 0, &desc, D3D12_RESOURCE_STATE_COPY_DEST, nullptr, IID_PPV_ARGS(&TrailBuffer))))
	{
		Release_Trail();
		return;
	}
	TrailGPU = TrailBuffer->GetGPUVirtualAddress();
	TrailMemory[0] = TrailMemory[1] = TrailNumber = TrailSubmitted = 0;
	TrailFrameCount = 0;
}

void Write_Trail_Mark(ID3D12GraphicsCommandList2 * list, unsigned begun, unsigned finished)
{
	const D3D12_WRITEBUFFERIMMEDIATE_PARAMETER values[2] = { { TrailGPU, begun }, { TrailGPU + sizeof(unsigned), finished } };
	static const D3D12_WRITEBUFFERIMMEDIATE_MODE modes[2] = { D3D12_WRITEBUFFERIMMEDIATE_MODE_MARKER_IN, D3D12_WRITEBUFFERIMMEDIATE_MODE_MARKER_OUT };
	list->WriteBufferImmediate(2, values, modes);
}

// Before an operation is recorded. what: a literal.
__declspec(noinline) void Trail_Operation(const char * what, ID3D12GraphicsCommandList2 * list = TrailList.Get())
{
	if (!list)
	{
		return;
	}
	TrailEntry & entry = TrailEntries[++TrailNumber % TRAIL_ENTRIES];
	entry.Pass = TrailPass;
	entry.What = what;
	entry.Marked = true;
	Write_Trail_Mark(list, TrailNumber, TrailNumber - 1);
}

// Kept out of the draw function, which runs without it on nearly every computer.
__declspec(noinline) void Trail_Draw(const DX12DrawDesc & desc, unsigned count, int game_vs, int game_ps)
{
	TrailEntry & entry = TrailEntries[++TrailNumber % TRAIL_ENTRIES];
	entry.Pass = TrailPass;
	entry.What = nullptr;
	entry.Count = count;
	entry.GameVS = (short)game_vs;
	entry.GamePS = (short)game_ps;
	entry.FVF = desc.FVF;
	entry.Test = desc.AlphaTestEnable;
	entry.Blend = desc.AlphaBlendEnable;
	entry.ToTexture = TargetColor != nullptr;
	strncpy(entry.Object, DX12Device_Trail_Object ? DX12Device_Trail_Object : "", sizeof(entry.Object) - 1);
	const DX12TextureClass * texture = desc.Textures[0];
	if (texture)
	{
		entry.Width = (unsigned short)texture->Get_Width();
		entry.Height = (unsigned short)texture->Get_Height();
		memcpy(entry.Texture, texture->Get_Short_Name(), sizeof(entry.Texture));
	}
	else
	{
		entry.Width = entry.Height = 0;
		entry.Texture[0] = '\0';
	}
	entry.Marked = TrailNumber % TrailInterval == 0;
	if (entry.Marked)
	{
		Write_Trail_Mark(TrailList.Get(), TrailNumber, TrailNumber - 1);
	}
}

void Trail_Begin_Frame()
{
	TrailFrame & frame = TrailFrames[TrailFrameCount++ % TRAIL_FRAMES];
	frame.Frame = DX12Device::Get_Frame_Number();
	frame.First = TrailNumber + 1;
	const TrailFrame & before = TrailFrames[(TrailFrameCount - 2) % TRAIL_FRAMES];
	TrailInterval = TrailFrameCount > 1 && frame.First - before.First > TRAIL_MANY_DRAWS ? TRAIL_INTERVAL : 1;
	TrailPass = "ground";
}

// Everything recorded so far is the last of its command list.
void Trail_End_List(ID3D12GraphicsCommandList2 * list = TrailList.Get())
{
	if (list)
	{
		Write_Trail_Mark(list, TrailNumber, TrailNumber);
	}
}

// One operation in a few words, for the crash record.
int Describe_Trail_Entry(const TrailEntry & entry, char * text, size_t size)
{
	if (entry.What)
	{
		return snprintf(text, size, "%s", entry.What);
	}
	char shader[64] = "";
	if (entry.GameVS >= 0 || entry.GamePS >= 0)
	{
		const char * vs = entry.GameVS >= 0 ? DX12GameShaders_Get_Name(entry.GameVS) : "-";
		const char * ps = entry.GamePS >= 0 ? DX12GameShaders_Get_Name(entry.GamePS) : "-";
		snprintf(shader, sizeof(shader), ", shaders %s/%s", vs ? vs : "?", ps ? ps : "?");
	}
	return snprintf(text, size, "%s draw %u %s '%s' %ux%u, 0x%x%s%s%s%s", entry.Pass ? entry.Pass : "?", entry.Count, entry.Object[0] ? entry.Object : "-",
		entry.Texture, (unsigned)entry.Width, (unsigned)entry.Height, entry.FVF, entry.Test ? " test" : "", entry.Blend ? " blend" : "",
		entry.ToTexture ? " to texture" : "", shader);
}

void Describe_Trail(char * text, size_t size)
{
	text[0] = '\0';
	if (TrailMemory == nullptr || TrailNumber == 0)
	{
		return;
	}
	const unsigned finished = TrailMemory[1];
	// The next mark was not reached: what lies before it may have begun as well.
	unsigned last = TrailMemory[0];
	while ((int)(TrailSubmitted - last) > 0 && !TrailEntries[(last + 1) % TRAIL_ENTRIES].Marked)
	{
		++last;
	}
	int used = snprintf(text, size, "operations %u finished, %u begun, %u given", finished, TrailMemory[0], TrailSubmitted);
	for (unsigned i = 0; i < TRAIL_FRAMES && i < TrailFrameCount; ++i)
	{
		const TrailFrame & frame = TrailFrames[(TrailFrameCount - 1 - i) % TRAIL_FRAMES];
		if ((int)(finished + 1 - frame.First) >= 0)
		{
			used += snprintf(text + used, size - used, ", frame %llu from %u", frame.Frame, frame.First);
			break;
		}
	}
	if ((int)(last - finished) <= 0)
	{
		snprintf(text + used, size - used, "; nothing was running");
		return;
	}
	if (TrailNumber - finished >= TRAIL_ENTRIES)
	{
		snprintf(text + used, size - used, "; the operations are overwritten");
		return;
	}
	used += snprintf(text + used, size - used, "; running: ");
	char before[160] = "";
	unsigned same = 0;
	unsigned shown = 0;
	for (unsigned number = finished + 1; ; ++number)
	{
		char line[160] = "";
		const bool end = (int)(last - number) < 0;
		if (!end)
		{
			Describe_Trail_Entry(TrailEntries[number % TRAIL_ENTRIES], line, sizeof(line));
			if (strcmp(line, before) == 0)
			{
				++same;
				continue;
			}
		}
		if (same > 1 && used + 20 < (int)size)
		{
			used += snprintf(text + used, size - used, " x%u", same);
		}
		if (end)
		{
			return;
		}
		if (++shown > 14 || used + 200 > (int)size)
		{
			snprintf(text + used, size - used, " | and %u more", last - number + 1);
			return;
		}
		used += snprintf(text + used, size - used, "%s%s", before[0] ? " | " : "", line);
		memcpy(before, line, sizeof(before));
		same = 1;
	}
}

void Describe_Fault_Blocks(const char * what, const D3D12_DRED_ALLOCATION_NODE * node, char * text, size_t size, int & used)
{
	for (int i = 0; node != nullptr && i < 4 && used + 100 < (int)size; ++i, node = node->pNext)
	{
		used += snprintf(text + used, size - used, "; %s '%.60ls' type %d", what, node->ObjectNameW ? node->ObjectNameW : L"", (int)node->AllocationType);
	}
}

// Only after the device is gone: the address the card could not read or write, and the blocks there.
void Describe_Page_Fault(char * text, size_t size)
{
	text[0] = '\0';
	ComPtr<ID3D12DeviceRemovedExtendedData> data;
	D3D12_DRED_PAGE_FAULT_OUTPUT fault;
	memset(&fault, 0, sizeof(fault));
	if (!D3D || D3D->GetDeviceRemovedReason() == S_OK || FAILED(D3D.As(&data)) || FAILED(data->GetPageFaultAllocationOutput(&fault)))
	{
		return;
	}
	if (fault.PageFaultVA == 0)
	{
		snprintf(text, size, "no page fault reported");
		return;
	}
	int used = snprintf(text, size, "page fault at 0x%llx", (unsigned long long)fault.PageFaultVA);
	Describe_Fault_Blocks("there is", fault.pHeadExistingAllocationNode, text, size, used);
	Describe_Fault_Blocks("released was", fault.pHeadRecentFreedAllocationNode, text, size, used);
}
