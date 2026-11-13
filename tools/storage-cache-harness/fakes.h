// SPDX-FileCopyrightText: Copyright 2026 Vibeden contributors
// SPDX-License-Identifier: GPL-3.0-or-later
// Included by extract.py AFTER the actual cache page constants. Fake I/O sinks only.
struct BufferId {
    size_t index{};
    explicit operator bool() const { return index != 0; }
};
struct BufferCopy { size_t src_offset, dst_offset, size; };
inline std::vector<char> call_order;   ///< S = SynchronizeBuffer, U = MarkUsage, M = MarkWrittenBuffer
struct Buffer : VideoCommon::BufferBase {
    VideoCommon::UsageTracker tracker;
    Buffer(DAddr addr, u64 size) : BufferBase(addr,size), tracker(size) {}
    std::vector<std::pair<u64,u64>> usages;   ///< Every MarkUsage, in call order (inventory 7.9.28)
    void MarkUsage(u64 offset, u64 size) { call_order.push_back('U'); usages.emplace_back(offset,size); tracker.Track(offset,size); }
};
struct Runtime {
    int allocations=0, clears=0;
    u64 GetMaxStorageBufferRange() const { return u64{1}<<40; }
    u32 GetStorageBufferAlignment() const { return 256; }
    std::vector<BufferCopy> joins;
    void ClearBuffer(Buffer&,u32,size_t,u32) { ++clears; }
    template<class Copies> void CopyBuffer(Buffer&,Buffer&,const Copies& copies,bool) {
        joins.insert(joins.end(),copies.begin(),copies.end());
    }
};
struct Slots {
    std::vector<std::unique_ptr<Buffer>> values{1};
    bool contains(BufferId id) const { return id.index < values.size() && bool(values[id.index]); }
    Buffer& operator[](BufferId id) { return *values.at(id.index); }
    BufferId insert(Runtime& r, DAddr addr,u64 size,bool) {
        ++r.allocations;
        values.push_back(std::make_unique<Buffer>(addr,size));
        return {values.size()-1};
    }
};
struct Async { size_t offset=13; std::array<u8,256> bytes{}; };
struct DeviceMemory {
    std::vector<std::pair<DAddr,std::vector<u8>>> writes;
    void WriteBlockUnsafe(DAddr addr,const u8* data,size_t size) {
        writes.emplace_back(addr,std::vector<u8>(data,data+size));
    }
};
namespace VideoCommon {
template<class Wait> std::span<u8> ReadDownload(Runtime&,Async& data,Wait) { return data.bytes; }
namespace ListDiag { inline void NotePopHook(DAddr,DAddr,const u8*) {} }
namespace CmdDiag { inline void Outcome(bool,int) {} }
}
struct Engine {
    bool native=true;
    int checks=0;
    bool IsNativeMode() { ++checks; return native; }
    // Inventory 7.9.26: the QMD fields and the indirect mode the real adapter reads. Data only.
    struct { u32 block_dim_x=1,block_dim_y=1,block_dim_z=1,grid_dim_x=1,grid_dim_y=1,grid_dim_z=1; } launch_description;
    std::optional<GPUVAddr> indirect;
    std::optional<GPUVAddr> GetIndirectComputeAddress() const { return indirect; }
};
using GLintptr = long long;
inline int gl_calls=0;
inline void glDispatchComputeIndirect(GLintptr) { ++gl_calls; }
inline void glDispatchCompute(u32,u32,u32) { ++gl_calls; }

struct Binding { DAddr device_addr{}; GPUVAddr gpu_addr{}; u32 size{}; BufferId buffer_id{}; u32 mark_size{}; u32 sync_size{}; };
inline constexpr Binding NULL_BINDING{};
struct FakeGpu {
    u64 DeviceContiguousSize(GPUVAddr,u64 request) const { return (std::min)(u64{6}<<30,request); }
    std::optional<DAddr> GpuToCpuAddress(GPUVAddr addr) const { return addr; }
    // Inventory 7.9.26: guest words (the pointer a descriptor reads) and the mapped size, as stored by the case.
    std::map<GPUVAddr,u64> words;
    u64 mapped_size=u64{34}<<20;
    template<class T> T Read(GPUVAddr addr) const { const auto it=words.find(addr); return it==words.end()?T{}:static_cast<T>(it->second); }
    u64 GetMemoryLayoutSize(GPUVAddr) const { return mapped_size; }
};
using VideoCommon::StorageBufferSize;
template<class P>
class BufferCache {
public:
    using Buffer = ::Buffer;
    struct OverlapResult {
        boost::container::small_vector<BufferId,16> ids;
        DAddr begin,end;
        bool has_stream_leap;
    };
    Runtime runtime;
    FakeGpu gpu;
    FakeGpu* gpu_memory=&gpu;
    VideoCommon::NativeStorageCaps native_storage_caps;
    // Inventory 7.9.26: the three are the real methods; the engine and the memory behind them only hold data.
    Engine engine;
    Engine* kepler_compute=&engine;
    Binding ComputeStorageBufferBinding(GPUVAddr,u32,bool,const Shader::StorageWriteExtent&) const;
    Binding StorageBufferBinding(GPUVAddr,u32,bool,bool,const VideoCommon::NativeWriteReach& ={}) const;
    Binding NativeStorageBinding(GPUVAddr,u32,bool,u64,const VideoCommon::NativeWriteReach& ={}) const;
    Slots slot_buffers;
    std::map<u64,BufferId> page_table;
    bool full_download=false;
    Common::RangeSet<DAddr> cpu_read_ranges, uncommitted_gpu_modified_ranges, gpu_modified_ranges;
    Common::OverlapRangeSet<DAddr> async_downloads;
    std::deque<std::optional<Async>> async_buffers;
    std::deque<Async> async_buffers_death_ring;
    std::deque<boost::container::small_vector<BufferCopy,4>> pending_downloads;
    DeviceMemory device_memory;
    bool AsyncBufferDownloads() const { return full_download; }
    void QueueDownload(DAddr,u64);
    void PopAsyncBuffers();
    OverlapResult ResolveOverlaps(DAddr,u32);
    BufferId CreateBuffer(DAddr,u32,bool=false);
    void JoinOverlap(BufferId,BufferId,bool);
    void Register(BufferId id) {
        auto& b=slot_buffers[id]; b.setLRUID(0);
        for (DAddr a=b.CpuAddr(); a<b.CpuAddr()+b.SizeBytes(); a+=CACHING_PAGESIZE)
            page_table[a>>CACHING_PAGEBITS]=id;
    }
    // Inventory 7.9.25: SynchronizeStorageBinding is the real method; the synchronizations it asks for are recorded.
    u64 frame_tick=0;
    std::vector<std::pair<DAddr,u32>> synchronized;
    bool SynchronizeBuffer(Buffer&,DAddr addr,u32 size) { call_order.push_back('S'); synchronized.emplace_back(addr,size); return true; }
    // Inventory 7.9.28: the use and the write mark are part of the real method; both fakes only record, in one order.
    struct Written { BufferId id; DAddr addr; u32 size; bool needs_sync; };
    std::vector<Written> written;
    void MarkWrittenBuffer(BufferId id,DAddr addr,u32 size,bool needs_sync=false) {
        call_order.push_back('M');
        written.push_back({id,addr,size,needs_sync});
    }
    VideoCommon::NativeStorageUse SynchronizeAndMarkStorageBinding(Buffer&,const Binding&,bool is_written,bool needs_sync);
    void TouchBuffer(Buffer&,BufferId) {}
    void DeleteBuffer(BufferId id,bool) { slot_buffers.values[id.index].reset(); }
};

// Inventory 7.9.37 (P1): the members the real Map, MapSparse and Unmap use. The table operations only record the
// generation they see and whether the command map mutex is held.
enum class PTEKind : u8 { PITCH = 0, INVALID = 0xff };
struct FakeMemoryManager {
    enum class EntryType : u64 { Free = 0, Reserved = 1, Mapped = 2 };
    struct Op { u64 generation; bool big; EntryType type; bool locked; };
    struct Rasterizer {
        FakeMemoryManager* owner{};
        void UnmapMemory(DAddr, size_t) { owner->Record(false, EntryType::Free); }
    };
    std::unique_ptr<std::shared_mutex> command_map_mutex;
    VideoCommon::MapGeneration mapping_generation;
    std::vector<Op> ops;
    Rasterizer raster{this};
    Rasterizer* rasterizer = &raster;
    bool Locked() const {
        if (!command_map_mutex) return false;
        if (command_map_mutex->try_lock_shared()) { command_map_mutex->unlock_shared(); return false; }
        return true;
    }
    void Record(bool big, EntryType type) { ops.push_back({mapping_generation.Read(), big, type, Locked()}); }
    GPUVAddr PageTableOp(GPUVAddr a, DAddr, size_t, PTEKind, EntryType t) { Record(false, t); return a; }
    GPUVAddr BigPageTableOp(GPUVAddr a, DAddr, size_t, PTEKind, EntryType t) { Record(true, t); return a; }
    template <bool is_gpu_address>
    void GetSubmappedRangeImpl(GPUVAddr, size_t, boost::container::small_vector<std::pair<DAddr, size_t>, 32>& r) const {
        r.emplace_back(DAddr{0x1000}, size_t{0x1000});
    }
    GPUVAddr Map(GPUVAddr gpu_addr, DAddr dev_addr, std::size_t size, PTEKind kind, bool is_big_pages);
    GPUVAddr MapSparse(GPUVAddr gpu_addr, std::size_t size, bool is_big_pages);
    void Unmap(GPUVAddr gpu_addr, std::size_t size);
};
