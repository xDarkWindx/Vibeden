// SPDX-FileCopyrightText: Copyright 2026 Vibeden contributors
// SPDX-License-Identifier: GPL-3.0-or-later
// Included by extract.py AFTER the actual cache page constants. Fake I/O sinks only.
struct BufferId {
    size_t index{};
    explicit operator bool() const { return index != 0; }
    bool operator==(const BufferId&) const = default;
};
inline constexpr size_t NUM_STAGES = 5;
inline constexpr size_t NUM_STORAGE_BUFFERS = 32;
// Inventory 7.9.50: the compute positions and their masks (the real ComputeStorageMask).
inline constexpr size_t NUM_COMPUTE_STORAGE_BUFFERS = 128;
using VideoCommon::ComputeStorageMask;
inline constexpr size_t NUM_GRAPHICS_UNIFORM_BUFFERS = 32;
// Inventory 7.9.37 (P4): UpdateUniformBuffers skips the native root-table banks; none here.
namespace Tegra::NativeRootTables { inline bool IsBank(u32) { return false; } }
struct BufferCopy { size_t src_offset, dst_offset, size; };
inline std::vector<char> call_order;   ///< S = SynchronizeBuffer, U = MarkUsage, M = MarkWrittenBuffer
struct Buffer : VideoCommon::BufferBase {
    VideoCommon::UsageTracker tracker;
    Buffer(DAddr addr, u64 size) : BufferBase(addr,size), tracker(size) {}
    std::vector<std::pair<u64,u64>> usages;   ///< Every MarkUsage, in call order (inventory 7.9.28)
    bool IsSparseCompatible() const { return true; }
    void MarkUsage(u64 offset, u64 size) { call_order.push_back('U'); usages.emplace_back(offset,size); tracker.Track(offset,size); }
};
// Inventory 7.9.37 (P3): the fence mode FindBuffer and the memos read.
namespace Settings {
inline bool accurate_fences=false;
inline bool IsGPUFenceBehaviorAccurate() { return accurate_fences; }
}
struct Runtime {
    int allocations=0, clears=0;
    bool grouped=false;
    bool UseGroupedStorage() const { return grouped; }
    // Inventory 7.9.50: the driver limit of the bound storage buffers some Vulkan drivers have.
    bool limit_dynamic=false;
    u32 max_dynamic=0;
    bool ShouldLimitDynamicStorageBuffers() const { return limit_dynamic; }
    u32 GetMaxDynamicStorageBuffers() const { return max_dynamic; }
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
    // Inventory 7.9.50: the constant buffers BindComputeStorageBuffer reads its descriptor from. Data only.
    struct Cbuf { GPUVAddr address{}; GPUVAddr Address() const { return address; } };
    struct { u32 block_dim_x=1,block_dim_y=1,block_dim_z=1,grid_dim_x=1,grid_dim_y=1,grid_dim_z=1;
             u32 const_buffer_enable_mask=0; std::array<Cbuf,8> const_buffer_config{}; } launch_description;
    std::optional<GPUVAddr> indirect;
    std::optional<GPUVAddr> GetIndirectComputeAddress() const { return indirect; }
    // docs/critical-path-study.md 8.6, SL-5: a grid a list slot holds is unknown, as an indirect one.
    std::optional<u32> list_slot;
    std::optional<u32> GetIndirectListSlot() const { return list_slot; }
};
using GLintptr = long long;
inline int gl_calls=0;
inline void glDispatchComputeIndirect(GLintptr) { ++gl_calls; }
inline void glDispatchCompute(u32,u32,u32) { ++gl_calls; }

struct Binding {
    DAddr device_addr{}; GPUVAddr gpu_addr{}; u32 size{}; BufferId buffer_id{};
    u32 segment_first{}; u32 segment_count{}; u32 segment_offset{}; u32 segment_size{}; bool segment_written{};
    u32 mark_size{}; u32 sync_size{};
    bool operator==(const Binding&) const = default;
};
inline constexpr Binding NULL_BINDING{};
inline constexpr BufferId NULL_BUFFER_ID{};
struct MultiRangeSegment { BufferId buffer_id; DAddr device_addr{}; u32 size{}; };
struct FakeGpu {
    // Inventory 7.9.37: the address space, its map generation and a mapping the cases can change (with or without the
    // generation, the latter standing for a writer outside the protocol). `on_contiguous` runs inside the computation.
    size_t id=1;
    VideoCommon::MapGeneration generation;
    size_t GetID() const { return id; }
    u64 CommandMapGeneration() const { return generation.Read(); }
    u64 device_offset=0;
    bool unmapped=false;
    u64 contiguous_limit=u64{6}<<30;
    mutable u64 contiguous_calls=0;
    std::function<void()> on_contiguous;
    u64 DeviceContiguousSize(GPUVAddr,u64 request) const {
        ++contiguous_calls;
        if (on_contiguous) on_contiguous();
        return (std::min)(contiguous_limit,request);
    }
    // Inventory 7.9.42: single addresses a case leaves unmapped (a table entry), besides the switch for everything.
    std::set<GPUVAddr> unmapped_at;
    std::optional<DAddr> GpuToCpuAddress(GPUVAddr addr) const {
        if (unmapped || unmapped_at.contains(addr)) return std::nullopt;
        return addr+device_offset;
    }
    // Inventory 7.9.26: guest words (the pointer a descriptor reads) and the mapped size, as stored by the case.
    std::map<GPUVAddr,u64> words;
    u64 mapped_size=u64{34}<<20;
    template<class T> T Read(GPUVAddr addr) const { const auto it=words.find(addr); return it==words.end()?T{}:static_cast<T>(it->second); }
    // Inventory 7.9.59: MemoryManager::TryRead, empty where the address is not mapped. Only `unmapped_at` makes a word
    // unreadable: the switch for everything stands for the buffer pointers' mapping (the cases of the pointer's own
    // reasons keep reading their slot). `try_reads` counts the reads, one per word.
    mutable u64 try_reads=0;
    template<class T> std::optional<T> TryRead(GPUVAddr addr) const {
        ++try_reads;
        if (unmapped_at.contains(addr)) return std::nullopt;
        return Read<T>(addr);
    }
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
    static constexpr size_t NO_STORAGE_MEMO = ~size_t{0};
    Binding ComputeStorageBufferBinding(GPUVAddr,u32,bool,const Shader::StorageWriteExtent&,size_t =NO_STORAGE_MEMO,u32 =VideoCommon::NO_TABLE_ENTRY) const;
    Binding StorageBufferBinding(GPUVAddr,u32,bool,bool,const VideoCommon::NativeWriteReach& ={},size_t =NO_STORAGE_MEMO,size_t =0,u32 =VideoCommon::NO_TABLE_ENTRY) const;
    Binding NativeStorageBinding(GPUVAddr,u32,bool,u64,const VideoCommon::NativeWriteReach& ={}) const;
    Binding NativeStorageBindingAt(size_t,size_t,GPUVAddr,u32,bool,const VideoCommon::NativeWriteReach&) const;
    Binding ComputeNativeStorageBinding(GPUVAddr,bool,u64,const VideoCommon::NativeWriteReach&,VideoCommon::NativeStorageEffects&) const;
    void ApplyNativeStorageEffects(const VideoCommon::NativeStorageEffects&,u32) const;
    // Inventory 7.9.37: the channel is only an identity in the keys here.
    struct Channel {
        std::array<std::array<Binding,NUM_STORAGE_BUFFERS>,NUM_STAGES> storage_buffers{};
        std::array<u32,NUM_STAGES> enabled_storage_buffers{}, written_storage_buffers{};
        std::array<Binding,NUM_COMPUTE_STORAGE_BUFFERS> compute_storage_buffers{};
        ComputeStorageMask enabled_compute_storage_buffers{}, written_compute_storage_buffers{};
        u32 total_compute_storage_buffers{}, image_compute_texture_buffers{};
        std::array<std::array<Binding,NUM_GRAPHICS_UNIFORM_BUFFERS>,NUM_STAGES> uniform_buffers{};
        std::array<u32,NUM_STAGES> enabled_uniform_buffer_masks{}, dirty_uniform_buffers{};
    } channel_a, channel_b;
    // P4: the real bind, disable and update of graphics uniform buffers (OpenGL-like persistent bindings, so the dirty
    // marks are visible).
    static constexpr bool HAS_PERSISTENT_UNIFORM_BUFFER_BINDINGS = true;
    struct Maxwell { struct { bool native_turing=false; } macro; const auto& GetNativeMacroEngine() const { return macro; } } maxwell;
    Maxwell* maxwell3d=&maxwell;
    std::array<std::array<VideoCommon::BindingMemo<VideoCommon::UniformBindMemoKey,DAddr>,NUM_GRAPHICS_UNIFORM_BUFFERS>,NUM_STAGES> uniform_bind_memo{};
    void BindGraphicsUniformBuffer(size_t,u32,GPUVAddr,u32);
    void DisableGraphicsUniformBuffer(size_t,u32);
    void UpdateUniformBuffers(size_t);
    template <typename Func>
    static void ForEachEnabledBit(u32 enabled_mask, Func&& func) {
        for (u32 index = 0; enabled_mask != 0; ++index, enabled_mask >>= 1) {
            const int disabled_bits = std::countr_zero(enabled_mask);
            index += disabled_bits;
            enabled_mask >>= disabled_bits;
            func(index);
        }
    }
    // Inventory 7.9.50: as buffer_cache_base.h, the compute masks.
    template <typename Func>
    static void ForEachEnabledBit(const ComputeStorageMask& enabled_mask, Func&& func) {
        enabled_mask.ForEach(func);
    }
    // P3: the real resolution and its memo over the real FindBuffer, ChangeRegister and the update loops.
    u64 binding_epoch=1;
    std::array<std::array<VideoCommon::BindingMemo<VideoCommon::StorageResolveMemoKey,BufferId>,NUM_COMPUTE_STORAGE_BUFFERS>,NUM_STAGES+1> storage_resolve_memo{};
    std::vector<MultiRangeSegment> graphics_segments, compute_segments;
    int fence_waits=0;
    void SynchronizeBufferWrites(Buffer&) { ++fence_waits; }
    BufferId FindBuffer(DAddr,u32,bool);
    // The real ResolveMultiRangeStorage needs the multi-range runtime and the virtual range cache; this one leaves
    // what it leaves on a single range, or the segments a case asks for (a binding the memo must not keep).
    u32 forced_segments=0;
    void ResolveMultiRangeStorage(Binding& binding,bool,std::vector<MultiRangeSegment>&) {
        binding.segment_first=0;
        binding.segment_count=binding.segment_offset=binding.segment_size=0;
        binding.segment_written=false;
        binding.segment_count=forced_segments;
    }
    void ResolveStorageBinding(size_t,u32,Binding&,bool,std::vector<MultiRangeSegment>&);
    void UpdateStorageBuffers(size_t);
    void UpdateComputeStorageBuffers();
    // Inventory 7.9.50: the real compute bind, unbind and the statistics of a wide dispatch.
    void UnbindComputeStorageBuffers();
    void BindComputeStorageBuffer(size_t,u32,u32,bool,const Shader::StorageWriteExtent&,u32);
    void NoteWideComputeStorageStats() const;
    template <bool insert> void ChangeRegister(BufferId);
    void Unregister(BufferId);
    u64 total_used_memory=0;
    // docs/draw-path-plan.md 11: the held-write mirror the real ChangeRegister keeps; null stands for the policy at `lock`.
    std::unique_ptr<VideoCommon::HeldWriteMirror> held_write_mirror;
    // critical-path-study.md 10.143 (BW1): the write states the real ChangeRegister revokes; null stands for locked.
    std::unique_ptr<VideoCommon::BufferWriteStateKeeper> write_keeper;
    struct { size_t next=0; size_t Insert(BufferId,u64) { return next++; } void Free(size_t) {} } lru_cache;
    Channel* channel_state=&channel_a;
    bool binding_memos_enabled=true;
    struct NativeStorageMemoValue { Binding binding; VideoCommon::NativeStorageEffects effects; };
    mutable std::array<std::array<VideoCommon::BindingMemo<VideoCommon::NativeStorageMemoKey,NativeStorageMemoValue>,NUM_COMPUTE_STORAGE_BUFFERS>,NUM_STAGES+1> native_storage_memo{};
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
    void Register(BufferId);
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
    // docs/gpu-produced-data-plan.md 15.25 item 3: the reach handed to the observer set.
    std::vector<std::pair<DAddr,u64>> reached;
    void NoteGpuReach(DAddr addr,u64 size) { call_order.push_back('R'); reached.emplace_back(addr,size); }
    VideoCommon::NativeStorageUse SynchronizeAndMarkStorageBinding(Buffer&,const Binding&,bool is_written,bool needs_sync);
    void TouchBuffer(Buffer&,BufferId) {}
    void DeleteBuffer(BufferId id,bool) { slot_buffers.values[id.index].reset(); }
};

// Inventory 7.9.37 (P1): the members the real Map, MapSparse and Unmap use. The table operations only record the
// generation they see and whether the command map mutex is held.
enum class PTEKind : u8 { PITCH = 0, INVALID = 0xff };
struct FakeMemoryManager {
    enum class EntryType : u64 { Free = 0, Reserved = 1, Mapped = 2 };
    /// contiguous_change and contiguous_runs_left: the DeviceContiguousSize memo seen by the operation (V8.3).
    struct Op { u64 generation; bool big; EntryType type; bool locked; bool contiguous_change; std::size_t contiguous_runs_left; };
    struct Rasterizer {
        FakeMemoryManager* owner{};
        void UnmapMemory(DAddr, size_t) { owner->Record(false, EntryType::Free); }
    };
    std::unique_ptr<std::shared_mutex> command_map_mutex;
    VideoCommon::MapGeneration mapping_generation;
    // docs/speed-round.md V8.3: the real memo and the real ContiguousChange (extract.py), with 64 KiB big pages.
    class ContiguousChange;
    VideoCommon::ContiguousRunCache<128> contiguous_runs;
    u64 big_page_size = 0x10000;
    std::vector<Op> ops;
    Rasterizer raster{this};
    Rasterizer* rasterizer = &raster;
    bool Locked() const {
        if (!command_map_mutex) return false;
        if (command_map_mutex->try_lock_shared()) { command_map_mutex->unlock_shared(); return false; }
        return true;
    }
    void Record(bool big, EntryType type) {
        ops.push_back({mapping_generation.Read(), big, type, Locked(), contiguous_runs.ChangeInProgress(),
                       contiguous_runs.ValidRuns()});
    }
    GPUVAddr PageTableOp(GPUVAddr a, DAddr, size_t, PTEKind, EntryType t) { Record(false, t); return a; }
    GPUVAddr BigPageTableOp(GPUVAddr a, DAddr, size_t, PTEKind, EntryType t) { Record(true, t); return a; }
    template <bool is_gpu_address>
    void GetSubmappedRangeImpl(GPUVAddr, size_t, boost::container::small_vector<std::pair<DAddr, size_t>, 32>& r) const {
        r.emplace_back(DAddr{0x1000}, size_t{0x1000});
    }
    // docs/speed-round.md V8.3: the real DeviceContiguousSize (extract.py) over a programmable walk.
    mutable int walks = 0;
    std::function<VideoCommon::ContiguousRun(GPUVAddr, std::size_t)> walk;
    VideoCommon::ContiguousRun WalkContiguousRun(GPUVAddr gpu_addr, std::size_t limit) const {
        ++walks;
        return walk(gpu_addr, limit);
    }
    std::size_t DeviceContiguousSize(GPUVAddr gpu_addr, std::size_t max_size) const;
    GPUVAddr Map(GPUVAddr gpu_addr, DAddr dev_addr, std::size_t size, PTEKind kind, bool is_big_pages);
    GPUVAddr MapSparse(GPUVAddr gpu_addr, std::size_t size, bool is_big_pages);
    void Unmap(GPUVAddr gpu_addr, std::size_t size);
    // docs/critical-path-study.md 10.19 and 10.23: the real held-unmap queue; outside a shutdown Unmap and MapSparse run
    // their bodies at once.
    void UnmapNow(GPUVAddr gpu_addr, std::size_t size);
    GPUVAddr MapSparseNow(GPUVAddr gpu_addr, std::size_t size, bool is_big_pages);
    struct DeferredUnmap {
        enum class Kind : u8 { Unmap, MapSparse };
        Kind kind;
        GPUVAddr gpu_addr;
        std::size_t size;
        bool is_big_pages;
    };
    Core::DeferredUnmapQueue<DeferredUnmap> deferred_unmaps;
};
