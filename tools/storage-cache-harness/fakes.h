// Included by extract.py AFTER the actual cache page constants. Fake I/O sinks only.
struct BufferId {
    size_t index{};
    explicit operator bool() const { return index != 0; }
};
struct BufferCopy { size_t src_offset, dst_offset, size; };
struct Buffer : VideoCommon::BufferBase {
    VideoCommon::UsageTracker tracker;
    Buffer(DAddr addr, u64 size) : BufferBase(addr,size), tracker(size) {}
    void MarkUsage(u64 offset, u64 size) { tracker.Track(offset,size); }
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
    Binding NativeStorageBinding(GPUVAddr,u32,bool,u64) const;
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
    bool SynchronizeBuffer(Buffer&,DAddr addr,u32 size) { synchronized.emplace_back(addr,size); return true; }
    VideoCommon::NativeStorageUse SynchronizeStorageBinding(Buffer&,const Binding&);
    void TouchBuffer(Buffer&,BufferId) {}
    void DeleteBuffer(BufferId id,bool) { slot_buffers.values[id.index].reset(); }
};
