// SPDX-FileCopyrightText: Copyright 2026 Vibeden contributors
// SPDX-License-Identifier: GPL-3.0-or-later

// docs/draw-path-plan.md 14 and 14.3 (MD): video_core/macro_read_md.h, the mechanism that answers a native macro's memory
// read without the drain, THE class and THE line the emulator logs, against a model of the guest memory, the GPU address
// space and the queue of entries the back has not run yet. Run by tools/frame-stats-harness (-O2, ThreadSanitizer,
// ASan+UBSan) and its macro-read-md-mutants.py.

#include <algorithm>
#include <cstdint>
#include <map>
#include <optional>
#include <random>
#include <set>
#include <span>
#include <string>
#include <vector>

#include <catch2/catch_test_macros.hpp>

#include "video_core/macro_read_md.h"

namespace {
namespace Md = VideoCommon::MacroReadMd;
namespace M = VideoCommon::MacroReadSim;
using Md::Mode;
using M::Reason;
using Word = std::uint32_t;

constexpr std::uint64_t GpuBase = 0x1'0000'0000; // above 4 GiB
constexpr std::uint64_t DeviceBase = 0x8000'0000;
constexpr std::uint64_t PageCount = 8;
constexpr std::uint64_t PageBytes = 4096;

bool Contains(const std::string& text, const std::string& part) {
    return text.find(part) != std::string::npos;
}

/// The guest memory (by DEVICE page), the GPU address space of one channel (page -> device page, bumping a generation when
/// it changes), and the entries the back has not run yet: they land when the front drains, through the mapping of that
/// moment, as the back does. Everything the Env interface of AnswerRead asks is answered here and counted.
class Model {
public:
    Model() {
        for (std::uint64_t page = 0; page < PageCount; ++page) {
            device_of[page] = (page * 5 + 3) % PageCount; // a permutation: a GPU address is never its device address
        }
        memory.resize(PageCount * PageBytes / 4);
        for (std::uint64_t index = 0; index < PageCount * PageBytes / 4; ++index) {
            memory[index] = 0x1000 + static_cast<Word>(index);
        }
    }

    // ---- The Env of AnswerRead ----
    /// The key of the memo, as the real Env: the address space in the high bits, the map generation in the low ones.
    std::uint64_t Generation() {
        ++calls.generation;
        return (space << 40) | generation;
    }
    /// The key of the snapshots: the address space alone (14.4).
    std::uint64_t AddressSpace() {
        ++calls.address_space;
        return space;
    }
    std::optional<std::uint64_t> DevicePage(std::uint64_t gpu) {
        ++calls.translations;
        const auto page = (gpu - GpuBase) / PageBytes;
        const auto found = device_of.find(page);
        if (found == device_of.end()) {
            return std::nullopt;
        }
        return DeviceBase + found->second * PageBytes + skew;
    }
    bool Readable(std::uint64_t address, std::uint64_t words) {
        ++calls.readable;
        if ((address & 3) != 0) {
            return false;
        }
        for (std::uint64_t byte = 0; byte < words * 4; byte += 4) {
            if (!Mapped(address + byte) || unreadable.contains((address + byte - GpuBase) / PageBytes)) {
                return false;
            }
        }
        return true;
    }
    void ReadUnsafe(std::uint64_t address, std::span<Word> words) {
        ++calls.read_unsafe;
        Read(address, words);
    }
    void Drain() {
        ++calls.drains;
        for (const Entry& entry : pending) {
            Apply(entry);
        }
        pending.clear();
        consumed = position;
        gpu_written.insert(written_at_drain.begin(), written_at_drain.end());
        written_at_drain.clear();
    }
    void FlushPages(std::uint64_t address, std::uint64_t bytes) {
        ++calls.flushes;
        flushed.push_back({address, bytes});
    }
    bool ReadSafe(std::uint64_t address, std::span<Word> words) {
        ++calls.read_safe;
        if (fail_reads || !Readable(address, words.size())) {
            return false;
        }
        Read(address, words);
        return true;
    }
    std::uint64_t Position() {
        ++calls.positions;
        return position;
    }
    /// The back's consumed position: everything sent before the last drain (a test may set it lower or higher).
    std::uint64_t Consumed() {
        ++calls.consumed;
        return consumed;
    }
    /// Whether the bits are fed (gpu_written_lists=cut).
    bool GpuWrittenFed() {
        ++calls.gpu_written_fed;
        return gpu_written_fed;
    }
    /// The session's GPU-written bit of a device page (the address of any byte in it).
    bool GpuWritten(std::uint64_t device) {
        ++calls.gpu_written;
        return gpu_written.contains(device / PageBytes * PageBytes);
    }
    void OnDifference(std::uint64_t address, std::size_t index, Word candidate, Word drained) {
        differences.push_back({address, index, candidate, drained});
    }

    // ---- The entries ----
    struct Entry {
        enum Kind { Store, Scatter } kind;
        std::uint64_t gpu; // Store: the address; Scatter: the page it writes into
        Word value;
        std::uint64_t seed;
    };
    /// The words a read would return if the back ran everything first.
    std::vector<Word> Expected(std::uint64_t address, std::size_t count) const {
        Model copy = *this;
        copy.Drain();
        std::vector<Word> words(count);
        copy.Read(address, words);
        return words;
    }
    void Apply(const Entry& entry) {
        if (entry.kind == Entry::Store) {
            if (Mapped(entry.gpu)) {
                memory[(DeviceAddress(entry.gpu) - DeviceBase) / 4] = entry.value;
            }
            return;
        }
        // A scatter: a draw's shader, a dispatch, a DMA: some words of the page change.
        std::mt19937_64 rng{entry.seed};
        const auto page = entry.gpu;
        for (int i = 0; i < 6; ++i) {
            const auto word = rng() % (PageBytes / 4);
            if (const auto gpu = GpuBase + page * PageBytes + word * 4; Mapped(gpu)) {
                memory[(DeviceAddress(gpu) - DeviceBase) / 4] = static_cast<Word>(rng());
            }
        }
    }
    void Send(const Entry& entry) {
        ++position;
        pending.push_back(entry);
    }
    void SendNothing() {
        ++position;
    }
    void Remap(std::uint64_t a, std::uint64_t b) {
        if (device_of.contains(a) && device_of.contains(b)) {
            std::swap(device_of[a], device_of[b]);
        }
        ++generation;
    }
    void Unmap(std::uint64_t page) {
        device_of.erase(page);
        ++generation;
    }
    void Map(std::uint64_t page, std::uint64_t device) {
        device_of[page] = device;
        ++generation;
    }

    bool Mapped(std::uint64_t gpu) const {
        return device_of.contains((gpu - GpuBase) / PageBytes);
    }
    std::uint64_t DeviceAddress(std::uint64_t gpu) const {
        return DeviceBase + device_of.at((gpu - GpuBase) / PageBytes) * PageBytes + (gpu & (PageBytes - 1));
    }
    void Read(std::uint64_t address, std::span<Word> words) const {
        for (std::size_t i = 0; i < words.size(); ++i) {
            words[i] = memory.at((DeviceAddress(address + i * 4) - DeviceBase) / 4);
        }
    }

    struct Calls {
        int generation{}, address_space{}, translations{}, readable{}, read_unsafe{}, drains{}, flushes{}, read_safe{}, positions{};
        int consumed{}, gpu_written{}, gpu_written_fed{};
    } calls;
    struct Difference {
        std::uint64_t address;
        std::size_t index;
        Word candidate, drained;
    };
    std::vector<Difference> differences;
    std::vector<std::pair<std::uint64_t, std::uint64_t>> flushed;
    std::map<std::uint64_t, std::uint64_t> device_of;
    std::vector<Word> memory;
    std::set<std::uint64_t> unreadable; ///< pages that translate but that ReadMacroMemory refuses (reserved, sparse)
    std::vector<Entry> pending;
    std::uint64_t generation{1};
    std::uint64_t space{1}; ///< the address space (memory manager id) this model's reads go through
    std::uint64_t position{100};
    std::uint64_t consumed{0};
    bool gpu_written_fed{true};              ///< gpu_written_lists=cut
    std::set<std::uint64_t> gpu_written;      ///< device page addresses with their GPU-written bit set
    std::set<std::uint64_t> written_at_drain; ///< device page addresses the next drain marks GPU-written
    bool fail_reads{false};
    std::uint64_t skew{0}; ///< a page that translates to an address that is not page aligned
};

/// The notes the front makes for each entry it sends, through the real Mechanism.
struct Front {
    Model model;
    Md::Mechanism mech;
    explicit Front(Mode mode, std::size_t write_cells = 1 << 10, std::size_t page_cells = 1 << 6, bool publish = false)
        : mech(mode, publish, write_cells, page_cells) {}

    void Upload(std::uint64_t gpu, Word value) {
        model.Send({Model::Entry::Store, gpu, value, 0});
        mech.NoteUpload(model, gpu, value, model.position);
    }
    void Report(std::uint64_t gpu, std::uint64_t bytes) {
        for (std::uint64_t i = 0; i < bytes; i += 4) { // the report's own bytes, whatever they are
            model.pending.push_back({Model::Entry::Store, gpu + i, 0xaaaa0000u + static_cast<Word>(i), 0});
        }
        ++model.position;
        mech.NoteWrite(model, gpu, bytes, model.position);
    }
    /// A semaphore of the puller: the same bytes land when the back runs the entry.
    void Semaphore(std::uint64_t gpu, std::uint64_t bytes) {
        for (std::uint64_t i = 0; i < bytes; i += 4) {
            model.pending.push_back({Model::Entry::Store, gpu + i, 0xbbbb0000u + static_cast<Word>(i), 0});
        }
        ++model.position;
        Md::NoteSemaphoreWrite(mech, model, gpu, bytes, model.position);
    }
    void Dispatch(std::uint64_t page, std::uint64_t seed) {
        model.Send({Model::Entry::Scatter, page, 0, seed});
        mech.NoteDispatch(model.position);
    }
    void Unranged(std::uint64_t page, std::uint64_t seed) {
        model.Send({Model::Entry::Scatter, page, 0, seed});
        mech.NoteUnranged(model.position);
    }
    void Draw() {
        model.SendNothing();
    }
    /// A shader wrote (a draw, no note) and a host-level wait made it visible.
    void ShaderWriteThenWait(std::uint64_t page, std::uint64_t seed) {
        model.Send({Model::Entry::Scatter, page, 0, seed});
        mech.NoteHostWait();
    }
    bool Read(std::uint64_t address, std::span<Word> words) {
        return Md::AnswerRead(&mech, model, address, words);
    }
    std::vector<Word> ReadWords(std::uint64_t address, std::size_t count) {
        std::vector<Word> words(count);
        CHECK(Read(address, words));
        return words;
    }
};

std::uint64_t Gpu(std::uint64_t page, std::uint64_t offset = 0) {
    return GpuBase + page * PageBytes + offset;
}
} // namespace

TEST_CASE("Macro read md: drain creates no mechanism and the read is the drained read", "[macro-read-md]") {
    CHECK_FALSE(Md::Runs(Mode::Drain));
    CHECK(Md::Runs(Mode::Verify));
    CHECK(Md::Runs(Mode::Snapshot));
    Model model;
    model.Send({Model::Entry::Store, Gpu(1, 8), 77, 0});
    std::vector<Word> words(2);
    CHECK(Md::AnswerRead(nullptr, model, Gpu(1, 8), words));
    CHECK(words[0] == 77);
    // Exactly what the code did before the mechanism: drain, then ReadMacroMemory. Nothing else was asked of the engine.
    CHECK(model.calls.drains == 1);
    CHECK(model.calls.read_safe == 1);
    CHECK(model.calls.generation == 0);
    CHECK(model.calls.translations == 0);
    CHECK(model.calls.readable == 1); // the one inside ReadSafe of the model
    CHECK(model.calls.positions == 0);
    CHECK(model.calls.flushes == 0);
    CHECK(model.calls.read_unsafe == 0);
    model.fail_reads = true;
    CHECK_FALSE(Md::AnswerRead(nullptr, model, Gpu(1, 8), words));
}

TEST_CASE("Macro read md: the first read drains, flushes the whole pages and takes the snapshot; the next is a hit",
          "[macro-read-md]") {
    Front f(Mode::Snapshot);
    f.model.Send({Model::Entry::Store, Gpu(2, 0x40), 5, 0}); // pending, not noted: before the snapshot
    CHECK(f.ReadWords(Gpu(2, 0x40), 2)[0] == 5);
    CHECK(f.model.calls.drains == 1);
    REQUIRE(f.model.flushed.size() == 1);
    CHECK(f.model.flushed[0] == std::pair<std::uint64_t, std::uint64_t>{Gpu(2), PageBytes});
    CHECK(f.mech.totals.misses[static_cast<std::size_t>(Reason::NoSnapshot)] == 1);
    // The second read: no drain, no flush; the guest memory as it is.
    CHECK(f.ReadWords(Gpu(2, 0x80), 4).size() == 4);
    CHECK(f.model.calls.drains == 1);
    CHECK(f.model.calls.flushes == 1);
    CHECK(f.model.calls.read_unsafe == 1);
    CHECK(f.mech.totals.hits == 1);
    // A read across two pages flushes both, whole.
    f.model.flushed.clear();
    f.ReadWords(Gpu(3, PageBytes - 8), 4);
    REQUIRE(f.model.flushed.size() == 1);
    CHECK(f.model.flushed[0] == std::pair<std::uint64_t, std::uint64_t>{Gpu(3), 2 * PageBytes});
}

TEST_CASE("Macro read md: the reasons, in order", "[macro-read-md]") {
    const auto snapped = [](Front& f) {
        CHECK(f.ReadWords(Gpu(1), 8).size() == 8);
        f.model.calls = {};
        (void)f.mech.Take();
    };
    const auto miss = [](Front& f, Reason reason) {
        std::vector<Word> words(8);
        CHECK(f.Read(Gpu(1), words));
        CHECK(f.model.calls.drains == 1);
        CHECK(f.mech.totals.misses[static_cast<std::size_t>(reason)] == 1);
        CHECK(f.mech.totals.hits + f.mech.totals.forwards == 0);
    };
    {   // Everything at once: the first reason that holds is the one counted.
        Front f(Mode::Snapshot);
        snapped(f);
        f.model.space = 2; // another channel's address space: the one thing that drops a snapshot at once
        f.ShaderWriteThenWait(1, 9);
        f.Unranged(1, 9);
        f.Dispatch(1, 9);
        f.Report(Gpu(1), 16);
        miss(f, Reason::Generation);
    }
    {   // A host wait, then an unranged writer, a dispatch and a report.
        Front f(Mode::Snapshot);
        snapped(f);
        f.ShaderWriteThenWait(1, 9);
        f.Unranged(1, 9);
        f.Dispatch(1, 9);
        f.Report(Gpu(1), 16);
        miss(f, Reason::Unranged);
    }
    {   // The unranged writer comes before the dispatch in the order of the reasons, whichever was sent first.
        Front f(Mode::Snapshot);
        snapped(f);
        f.Dispatch(1, 9);
        f.Unranged(1, 9);
        f.Report(Gpu(1), 16);
        miss(f, Reason::Unranged);
    }
    {
        Front f(Mode::Snapshot);
        snapped(f);
        f.Dispatch(1, 9);
        f.Upload(Gpu(1), 5);
        f.Report(Gpu(1, 16), 16);
        miss(f, Reason::Dispatch);
    }
    {   // A report on the words read is not an upload covering them.
        Front f(Mode::Snapshot);
        snapped(f);
        f.Upload(Gpu(1), 5);
        f.Report(Gpu(1, 16), 16);
        std::vector<Word> words(8);
        CHECK(f.Read(Gpu(1), words));
        CHECK(f.mech.totals.misses[static_cast<std::size_t>(Reason::Written)] == 1);
    }
    {   // An upload over some of the words only.
        Front f(Mode::Snapshot);
        snapped(f);
        f.Upload(Gpu(1), 5);
        f.Upload(Gpu(1, 4), 6);
        miss(f, Reason::Written);
    }
    {   // No snapshot: another page.
        Front f(Mode::Snapshot);
        snapped(f);
        std::vector<Word> words(2);
        CHECK(f.Read(Gpu(4), words));
        CHECK(f.mech.totals.misses[static_cast<std::size_t>(Reason::NoSnapshot)] == 1);
    }
}

TEST_CASE("Macro read md: a forward is the newest upload of each word, and only when every word is covered",
          "[macro-read-md]") {
    Front f(Mode::Snapshot);
    f.ReadWords(Gpu(1), 8);
    f.model.calls = {};
    f.Upload(Gpu(1, 0), 11);
    f.Upload(Gpu(1, 4), 12);
    f.Upload(Gpu(1, 0), 13); // the same word again: the newest wins
    f.Upload(Gpu(1, 8), 14);
    f.Upload(Gpu(1, 12), 15);
    const auto words = f.ReadWords(Gpu(1), 4);
    CHECK(words == std::vector<Word>{13, 12, 14, 15});
    CHECK(f.model.calls.drains == 0);
    CHECK(f.mech.totals.forwards == 1);
    // One word of five not covered: not a forward.
    f.Upload(Gpu(1, 0x20), 1);
    f.Upload(Gpu(1, 0x24), 2);
    f.Upload(Gpu(1, 0x28), 3);
    f.Upload(Gpu(1, 0x2c), 4);
    CHECK(f.ReadWords(Gpu(1, 0x20), 4) == std::vector<Word>{1, 2, 3, 4});
    CHECK(f.mech.totals.forwards == 2);
    CHECK(f.ReadWords(Gpu(1, 0x20), 5).size() == 5);
    CHECK(f.mech.totals.forwards == 2);
    CHECK(f.mech.totals.misses[static_cast<std::size_t>(Reason::Written)] == 1);
    // A forward over two pages.
    Front g(Mode::Snapshot);
    g.ReadWords(Gpu(2, PageBytes - 8), 4);
    g.Upload(Gpu(2, PageBytes - 8), 21);
    g.Upload(Gpu(2, PageBytes - 4), 22);
    g.Upload(Gpu(3, 0), 23);
    g.Upload(Gpu(3, 4), 24);
    CHECK(g.ReadWords(Gpu(2, PageBytes - 8), 4) == std::vector<Word>{21, 22, 23, 24});
    CHECK(g.mech.totals.forwards == 1);
}

TEST_CASE("Macro read md: positions are strict, and a snapshot is replaced by a drained read", "[macro-read-md]") {
    Front f(Mode::Snapshot);
    f.ReadWords(Gpu(1), 4); // snapshot at 100
    // An entry committed at the snapshot's position was drained by it: not newer.
    f.mech.NoteDispatch(100);
    f.mech.NoteUnranged(100);
    f.model.calls = {};
    f.ReadWords(Gpu(1), 4);
    CHECK(f.model.calls.drains == 0);
    f.model.position = 101;
    f.mech.NoteDispatch(101);
    f.ReadWords(Gpu(1), 4);
    CHECK(f.model.calls.drains == 1); // a miss, then the snapshot is taken again at the position now
    f.model.calls = {};
    f.ReadWords(Gpu(1), 4);
    CHECK(f.model.calls.drains == 0);
    // The same for an unranged writer and a noted write.
    f.model.position = 120;
    f.mech.NoteUnranged(120);
    f.ReadWords(Gpu(1), 4);
    CHECK(f.model.calls.drains == 1);
    f.model.calls = {};
    f.mech.NoteWrite(f.model, Gpu(1), 16, 120);
    f.ReadWords(Gpu(1), 4);
    CHECK(f.model.calls.drains == 0);
    f.model.position = 121;
    f.mech.NoteWrite(f.model, Gpu(1), 16, 121);
    f.ReadWords(Gpu(1), 4);
    CHECK(f.model.calls.drains == 1);
}

TEST_CASE("Macro read md: a read over pages with snapshots of different positions uses the oldest", "[macro-read-md]") {
    for (const bool older_first : {true, false}) {
        INFO(older_first);
        Front f(Mode::Snapshot);
        f.model.position = 100;
        f.ReadWords(Gpu(older_first ? 1 : 2), 2); // the page of the first words, snapshot at 100
        f.model.position = 150;
        f.mech.NoteDispatch(150);
        f.model.position = 200;
        f.ReadWords(Gpu(older_first ? 2 : 1), 2); // the other page, snapshot at 200: after the dispatch
        f.model.calls = {};
        std::vector<Word> across(4);
        CHECK(f.Read(Gpu(1, PageBytes - 8), across));
        CHECK(f.model.calls.drains == 1);
        CHECK(f.mech.totals.misses[static_cast<std::size_t>(Reason::Dispatch)] == 1);
    }
}

TEST_CASE("Macro read md: a host wait drops the snapshots taken before it, including at the same position",
          "[macro-read-md]") {
    Front f(Mode::Snapshot);
    f.ReadWords(Gpu(1), 4);
    f.model.calls = {};
    f.mech.NoteHostWait(); // no entry was sent: the position did not move
    f.ReadWords(Gpu(1), 4);
    CHECK(f.model.calls.drains == 1);
    CHECK(f.mech.totals.misses[static_cast<std::size_t>(Reason::Unranged)] == 1);
    f.model.calls = {};
    f.ReadWords(Gpu(1), 4); // taken after the wait: valid
    CHECK(f.model.calls.drains == 0);
}

TEST_CASE("Macro read md: a snapshot of another address space, an unmapped page and an unaligned read take the drained path",
          "[macro-read-md]") {
    Front f(Mode::Snapshot);
    f.ReadWords(Gpu(1), 4);
    f.model.space = 2;
    f.model.calls = {};
    f.ReadWords(Gpu(1), 4);
    CHECK(f.model.calls.drains == 1);
    CHECK(f.mech.totals.misses[static_cast<std::size_t>(Reason::Generation)] == 1);
    f.model.space = 1;
    // Unmapped: ReadSafe fails as the macro read does today; no snapshot.
    f.model.Unmap(5);
    std::vector<Word> words(2);
    f.model.calls = {};
    CHECK_FALSE(f.Read(Gpu(5), words));
    CHECK(f.model.calls.drains == 1);
    CHECK(f.mech.totals.untranslated == 1);
    // Unaligned.
    CHECK_FALSE(f.Read(Gpu(1, 2), words));
    CHECK(f.mech.totals.untranslated == 2);
    // A page that translates and that the checks of ReadMacroMemory refuse: not a decision, and the memory is not read.
    f.model.unreadable.insert(2);
    f.model.calls = {};
    CHECK_FALSE(f.Read(Gpu(2), words));
    CHECK(f.mech.totals.untranslated == 3);
    CHECK(f.model.calls.read_unsafe == 0);
    f.model.unreadable.clear();
    // Nothing to read.
    std::vector<Word> none;
    CHECK(f.Read(Gpu(1), none));
    CHECK(f.mech.totals.untranslated == 4);
    // A failed drained read stores no snapshot.
    Front g(Mode::Snapshot);
    g.model.fail_reads = true;
    CHECK_FALSE(g.Read(Gpu(1), words));
    g.model.fail_reads = false;
    g.model.calls = {};
    g.ReadWords(Gpu(1), 2);
    CHECK(g.model.calls.drains == 1);
}

TEST_CASE("Macro read md: a read that takes the drained path without a decision stores no snapshot", "[macro-read-md]") {
    Front f(Mode::Snapshot);
    f.ReadWords(Gpu(1), 4);
    f.model.position = 101;
    f.mech.NoteWrite(f.model, Gpu(1, 0x80), 16, 101); // a report on words the reads below do not touch
    // An empty read after a real one: the segments of the real one are still in the scratch.
    std::vector<Word> none;
    CHECK(f.Read(Gpu(1), none));
    // An unmapped read after it, and an unaligned one.
    std::vector<Word> words(2);
    CHECK_FALSE(f.Read(Gpu(1, 2), words));
    f.model.calls = {};
    f.ReadWords(Gpu(1, 0x80), 4);
    CHECK(f.model.calls.drains == 1); // the report is still newer than the snapshot
    CHECK(f.mech.totals.misses[static_cast<std::size_t>(Reason::Written)] == 1);
}

TEST_CASE("Macro read md: writers that do not translate or are not aligned are unranged", "[macro-read-md]") {
    Front f(Mode::Snapshot);
    f.ReadWords(Gpu(1), 4);
    f.model.calls = {};
    f.model.position = 101;
    f.mech.NoteUpload(f.model, Gpu(1, 2), 1, 101); // unaligned
    f.ReadWords(Gpu(1), 4);
    CHECK(f.model.calls.drains == 1);
    f.model.calls = {};
    f.ReadWords(Gpu(1), 4);
    CHECK(f.model.calls.drains == 0);
    f.model.Unmap(6);
    f.model.position = 103;
    f.mech.NoteUpload(f.model, Gpu(6, 0), 1, 103); // not mapped
    f.ReadWords(Gpu(1), 4);
    CHECK(f.model.calls.drains == 1);
    f.model.calls = {};
    f.ReadWords(Gpu(1), 4);
    f.model.position = 104;
    f.mech.NoteWrite(f.model, Gpu(6, 0), 16, 104); // a report on a page not mapped
    f.ReadWords(Gpu(1), 4);
    CHECK(f.model.calls.drains == 1);
    CHECK(f.mech.totals.unranged == 3);
}

TEST_CASE("Macro read md: sequential words cost one translation per page, and a new generation translates again",
          "[macro-read-md]") {
    Front f(Mode::Snapshot);
    f.model.calls = {};
    for (std::uint64_t word = 0; word < 64; ++word) {
        f.mech.NoteUpload(f.model, Gpu(1, word * 4), static_cast<Word>(word), 101);
    }
    CHECK(f.model.calls.translations == 1);
    CHECK(f.model.calls.generation == 64);
    f.mech.NoteUpload(f.model, Gpu(2, 0), 1, 101);
    CHECK(f.model.calls.translations == 2);
    f.model.Remap(1, 2);
    f.mech.NoteUpload(f.model, Gpu(1, 0), 1, 102);
    CHECK(f.model.calls.translations == 3);
    // The word lands on the device page the map had when it was noted, and the new map is used from then on.
    f.mech.NoteUpload(f.model, Gpu(1, 4), 1, 103);
    CHECK(f.model.calls.translations == 3);
    // Two GPU pages that share a cell of the memo are two translations.
    f.model.Map(1 + 256, 6);
    f.model.calls = {};
    f.mech.NoteUpload(f.model, Gpu(1, 0), 1, 104);
    f.mech.NoteUpload(f.model, Gpu(1 + 256, 0), 1, 105);
    f.mech.NoteUpload(f.model, Gpu(1, 0), 1, 106);
    CHECK(f.model.calls.translations == 3);
}

TEST_CASE("Macro read md: a read is translated into one segment per GPU page, the generation read first", "[macro-read-md]") {
    Front f(Mode::Snapshot);
    std::vector<M::Segment> segments;
    std::uint64_t space = 0;
    f.model.calls = {};
    CHECK(f.mech.Translate(f.model, Gpu(1, PageBytes - 8), 4, segments, space));
    CHECK(space == f.model.space);
    CHECK(f.model.calls.generation == 1); // the memo's key, read once before the walk
    REQUIRE(segments.size() == 2);
    CHECK(segments[0].address == f.model.DeviceAddress(Gpu(1, PageBytes - 8)));
    CHECK(segments[0].words == 2);
    CHECK(segments[1].address == f.model.DeviceAddress(Gpu(2)));
    CHECK(segments[1].words == 2);
    CHECK_FALSE(f.mech.Translate(f.model, Gpu(1, 2), 2, segments, space)); // not aligned
    CHECK(segments.empty());
    f.model.Unmap(2);
    CHECK_FALSE(f.mech.Translate(f.model, Gpu(1, PageBytes - 8), 4, segments, space)); // the second page is not mapped
}

TEST_CASE("Macro read md: a snapshot survives a map generation that leaves the translation equal (14.4)", "[macro-read-md]") {
    Front f(Mode::Snapshot);
    f.ReadWords(Gpu(1), 4);
    const auto gen_before = f.model.generation;
    f.model.Remap(6, 7); // pages nobody reads: only the generation moves
    f.model.Map(0 + 100, 2);
    CHECK(f.model.generation != gen_before);
    f.model.calls = {};
    CHECK(f.ReadWords(Gpu(1), 4).size() == 4);
    CHECK(f.model.calls.drains == 0); // it was a Generation miss (a drain) before 14.4
    CHECK(f.model.calls.translations == 1); // the memo missed: a walk of the table, not a drain
    CHECK(f.mech.totals.hits == 1);
    CHECK(f.mech.totals.misses[static_cast<std::size_t>(Reason::Generation)] == 0);
}

TEST_CASE("Macro read md: after a remap the read uses the snapshot state of the new device page (14.4)", "[macro-read-md]") {
    Front f(Mode::Snapshot);
    f.ReadWords(Gpu(1), 4); // snapshot of the device page of GPU page 1
    f.model.Remap(1, 2);    // GPU page 1 now names the device page GPU page 2 had: nobody snapshotted it
    f.model.calls = {};
    const auto words = f.ReadWords(Gpu(1), 4);
    CHECK(f.model.calls.drains == 1);
    CHECK(f.mech.totals.misses[static_cast<std::size_t>(Reason::NoSnapshot)] == 2); // the first read and this one
    CHECK(words == f.model.Expected(Gpu(1), 4));
    // The new device page has its snapshot now, and the old one keeps its own: remapping back is a hit again.
    f.model.calls = {};
    f.ReadWords(Gpu(1), 4);
    CHECK(f.model.calls.drains == 0);
    f.model.Remap(1, 2);
    f.model.calls = {};
    f.ReadWords(Gpu(1), 4);
    CHECK(f.model.calls.drains == 0);
    // A write noted on the new device page (through the new map) is seen by the read through the new map.
    f.model.Remap(1, 2);
    f.Report(Gpu(1), 16);
    f.model.calls = {};
    f.ReadWords(Gpu(1), 4);
    CHECK(f.model.calls.drains == 1);
    CHECK(f.mech.totals.misses[static_cast<std::size_t>(Reason::Written)] == 1);
}

TEST_CASE("Macro read md: a snapshot of one address space is not used by another (14.4)", "[macro-read-md]") {
    Front f(Mode::Snapshot);
    f.ReadWords(Gpu(1), 4);
    f.model.space = 2; // another channel reads the same GPU and device addresses through its own manager
    f.model.calls = {};
    f.ReadWords(Gpu(1), 4);
    CHECK(f.model.calls.drains == 1);
    CHECK(f.mech.totals.misses[static_cast<std::size_t>(Reason::Generation)] == 1);
    // The memo does not hand the first space's translation to the second either: its key carries the space.
    CHECK(f.model.calls.translations == 1);
}

TEST_CASE("Macro read md: a write in flight across a remap lands on the new page, unseen: the relaxation of 14.4",
          "[macro-read-md]") {
    // Declared hypothesis (draw-path-plan 14.4): the notes use the map of when the entry was sent, the back writes through
    // the map of when it runs. The global generation used to cover this by accident; the verify mode is what would catch
    // it in a game. If this case starts to pass the other way, the relaxation was closed and 14.4 must be rewritten.
    Front f(Mode::Snapshot, 1 << 16, 1 << 6); // tables big enough that the two device pages do not collide
    f.ReadWords(Gpu(1), 4); // snapshots of the device pages GPU pages 1 and 2 name now
    f.ReadWords(Gpu(2), 4);
    f.Upload(Gpu(1, 0), 0xdead);  // noted on the device page GPU page 1 names now
    f.model.Remap(1, 2);          // the back will run the store through the new map: it lands on the other page
    f.model.calls = {};
    const auto got = f.ReadWords(Gpu(1), 4); // the page the store really lands on: its snapshot is still "clean"
    CHECK(f.model.calls.drains == 0);
    CHECK(got != f.model.Expected(Gpu(1), 4));
}

TEST_CASE("Macro read md: a page that translates to an address that is not page aligned is not followed", "[macro-read-md]") {
    Front f(Mode::Snapshot);
    f.model.skew = 0x800;
    f.mech.NoteUpload(f.model, Gpu(1), 1, 101);
    CHECK(f.mech.totals.unranged == 1);
    CHECK(f.mech.totals.uploads == 0);
    CHECK(f.ReadWords(Gpu(1), 2).size() == 2);
    CHECK(f.mech.totals.untranslated == 1);
}

TEST_CASE("Macro read md: a ranged write over a page boundary is noted on both device pages", "[macro-read-md]") {
    Front f(Mode::Snapshot);
    f.ReadWords(Gpu(1, PageBytes - 16), 8);
    f.model.calls = {};
    f.mech.NoteWrite(f.model, Gpu(1, PageBytes - 8), 16, 101); // 8 bytes at the end of one page, 8 at the next
    std::vector<Word> words(8);
    CHECK(f.Read(Gpu(1, PageBytes - 16), words));
    CHECK(f.mech.totals.misses[static_cast<std::size_t>(Reason::Written)] == 1);    // The words of each page alone are written too, and the words just outside the range are not.
    std::vector<Word> second(2);
    CHECK(f.Read(Gpu(2), second));
    CHECK(f.mech.totals.misses[static_cast<std::size_t>(Reason::Written)] == 2);
    f.model.position = 101;
    std::vector<Word> outside(2);
    f.model.calls = {};
    CHECK(f.Read(Gpu(2, 8), outside));
    CHECK(f.model.calls.drains == 0);
}

TEST_CASE("Macro read md: a collision in the table of noted writes is a miss", "[macro-read-md]") {
    Front f(Mode::Snapshot, 4, 64);
    f.ReadWords(Gpu(1), 4);
    f.Report(Gpu(1), 16);
    f.mech.NoteUpload(f.model, Gpu(1, 16), 1, 105); // the cell of the first word of the report
    f.model.calls = {};
    std::vector<Word> words(4);
    CHECK(f.Read(Gpu(1), words));
    CHECK(f.mech.totals.misses[static_cast<std::size_t>(Reason::Collision)] == 1);
}

TEST_CASE("Macro read md: verify returns the drained words, counts the differences and keeps the snapshot",
          "[macro-read-md]") {
    Front f(Mode::Verify);
    f.ReadWords(Gpu(1), 4);
    const auto taken = f.mech.totals;
    CHECK(taken.misses[static_cast<std::size_t>(Reason::NoSnapshot)] == 1);
    f.model.calls = {};
    // A hit that is right: the candidate (the memory before the drain) is the drained read.
    CHECK(f.ReadWords(Gpu(1), 4) == f.model.Expected(Gpu(1), 4));
    CHECK(f.model.calls.drains == 1); // verify drains on a hit
    CHECK(f.model.calls.read_unsafe == 1);
    CHECK(f.mech.totals.hits == 1);
    CHECK(f.mech.totals.checks == 1);
    CHECK(f.mech.totals.differences == 0);
    CHECK(f.model.differences.empty());
    // A forward that is right.
    f.Upload(Gpu(1, 0), 41);
    f.Upload(Gpu(1, 4), 42);
    CHECK(f.ReadWords(Gpu(1), 2) == std::vector<Word>{41, 42});
    CHECK(f.mech.totals.forwards == 1);
    CHECK(f.mech.totals.differences == 0);
    // A hit whose candidate is stale: a draw wrote the word and nothing noted it (the hypothesis of 14 item 5 broken on
    // purpose). The macro gets the DRAINED word, and the difference is counted and reported with both values.
    f.model.Send({Model::Entry::Store, Gpu(1, 0x30), 99, 0});
    const auto before = f.model.memory.at((f.model.DeviceAddress(Gpu(1, 0x30)) - DeviceBase) / 4);
    CHECK(before != 99);
    const auto words = f.ReadWords(Gpu(1, 0x2c), 3);
    CHECK(words[1] == 99);
    CHECK(f.mech.totals.differences == 1);
    CHECK(f.mech.totals.differences_total == 1);
    REQUIRE(f.model.differences.size() == 1);
    CHECK(f.model.differences[0].address == Gpu(1, 0x2c));
    CHECK(f.model.differences[0].index == 1);
    CHECK(f.model.differences[0].candidate == before);
    CHECK(f.model.differences[0].drained == 99);
    // The window is taken, the process total stays.
    CHECK(f.mech.Take().differences == 1);
    CHECK(f.mech.totals.differences == 0);
    CHECK(f.mech.totals.differences_total == 1);
}

TEST_CASE("Macro read md: a verify hit or forward does not refresh the snapshot", "[macro-read-md]") {
    // The drained read of a hit flushes only the words read, so it says nothing about the other words of the page.
    for (const bool forward : {false, true}) {
        INFO(forward);
        Front f(Mode::Verify);
        f.ReadWords(Gpu(1), 4);          // snapshot at 100
        f.Report(Gpu(1, 0x100), 16);     // a report on words not read below, noted at 101
        if (forward) {
            f.Upload(Gpu(1, 0), 1);
            f.Upload(Gpu(1, 4), 2);
        }
        f.ReadWords(Gpu(1), forward ? 2 : 4);        // a hit or a forward; the position now is 101 or 103
        f.model.calls = {};
        f.ReadWords(Gpu(1, 0x100), 4);   // the report is newer than the original snapshot
        CHECK(f.mech.totals.misses[static_cast<std::size_t>(Reason::Written)] == 1);
        CHECK(f.mech.totals.differences == 0);
    }
}

TEST_CASE("Macro read md: a snapshot cell taken by another page is a replacement, counted", "[macro-read-md]") {
    Front f(Mode::Snapshot, 64, 2); // two page cells: the device pages 5 and 7 share one when the numbers fit
    f.ReadWords(Gpu(0), 2);
    f.ReadWords(Gpu(1), 2);
    f.ReadWords(Gpu(2), 2);
    f.ReadWords(Gpu(3), 2);
    const auto totals = f.mech.Take();
    CHECK(totals.pages == 2);
    CHECK(totals.replaced >= 2);
}

TEST_CASE("Macro read md: the mechanism answers like the drained read over random sequences", "[macro-read-md]") {
    // The oracle: whenever the mechanism answers without the drain (a hit or a forward), the words are those the drained
    // read returns in the model (every pending entry applied, in order, through the map of that moment).
    std::uint64_t answered = 0, forwarded = 0, drained = 0;
    for (std::uint64_t seed = 1; seed <= 300; ++seed) {
        std::mt19937_64 rng{seed};
        const Mode mode = seed % 3 == 0 ? Mode::Verify : Mode::Snapshot;
        const bool tiny = seed % 4 == 0; // small tables: collisions and replacements
        Front f(mode, tiny ? 16 : 1 << 10, tiny ? 4 : 1 << 6);
        std::uint64_t forwards_before = 0;
        for (int step = 0; step < 400; ++step) {
            const auto page = rng() % PageCount;
            const auto word = rng() % 6;       // a few words of the page: the same words come back
            const auto address = Gpu(page, word * 4);
            switch (rng() % 32) {
            case 0: case 1: case 2: case 3: case 4: case 5: { // uploads, one to five words
                const auto count = 1 + rng() % 5;
                const auto value = static_cast<Word>(rng());
                f.model.Send({Model::Entry::Store, address, value, 0});
                f.mech.NoteUpload(f.model, address, value, f.model.position);
                for (std::uint64_t i = 1; i < count; ++i) {
                    const auto more = static_cast<Word>(rng());
                    f.model.pending.push_back({Model::Entry::Store, address + i * 4, more, 0});
                    f.mech.NoteUpload(f.model, address + i * 4, more, f.model.position);
                }
                break;
            }
            case 6: case 7:
                f.Report(Gpu(page, (word / 4) * 16), 16);
                break;
            case 8:
                f.Semaphore(address, rng() % 2 == 0 ? 4 : 16);
                break;
            case 9:
                f.Dispatch(page, rng());
                break;
            case 10:
                f.Unranged(page, rng());
                break;
            case 11:
                f.ShaderWriteThenWait(page, rng());
                break;
            case 12: case 13:
                f.Draw();
                break;
            // The map changes only with nothing in flight: a write sent before a remap and run by the back after it lands
            // through the new map, which the snapshots no longer notice (the relaxation declared in 14.4, pinned by its
            // own case below). Everything else about the map still changes under the snapshots.
            case 14:
                if (rng() % 2 == 0 && f.model.pending.empty()) {
                    f.model.Remap(rng() % PageCount, rng() % PageCount);
                }
                break;
            case 15:
                if (!f.model.pending.empty()) {
                    break;
                }
                if (rng() % 4 == 0) {
                    f.model.Unmap(page);
                } else if (!f.model.Mapped(Gpu(page))) {
                    f.model.Map(page, rng() % PageCount);
                }
                break;
            default: { // reads: aligned or not, across pages or not, mapped or not
                const auto count = 1 + rng() % 8;
                const auto at = rng() % 32 == 0 ? address + 2 : address + (rng() % 4 == 0 ? PageBytes - 8 - word * 4 : 0);
                std::vector<Word> got(count);
                std::vector<Word> expected;
                const bool readable = f.model.Readable(at, count);
                if (readable) {
                    expected = f.model.Expected(at, count);
                }
                const auto drains_before = f.model.calls.drains;
                const bool ok = f.Read(at, got);
                CHECK(ok == readable);
                if (ok) {
                    REQUIRE(got == expected);
                    if (f.model.calls.drains == drains_before) {
                        ++answered;
                    } else {
                        ++drained;
                    }
                }
                break;
            }
            }
            if (f.mech.totals.forwards > forwards_before) {
                forwarded += f.mech.totals.forwards - forwards_before;
                forwards_before = f.mech.totals.forwards;
            }
        }
        if (mode == Mode::Verify) {
            // The decisions are those of snapshot, and the candidate was never different from the drained words.
            CHECK(f.mech.totals.differences == 0);
        }
    }
    // The sequences do reach the paths that are checked.
    CHECK(answered > 2000);
    CHECK(forwarded > 50);
    CHECK(drained > 2000);
}

TEST_CASE("Macro read md: verify and snapshot decide the same on the same sequence", "[macro-read-md]") {
    for (std::uint64_t seed = 1; seed <= 100; ++seed) {
        Md::Totals totals[2];
        for (int run = 0; run < 2; ++run) {
            std::mt19937_64 rng{seed};
            Front f(run == 0 ? Mode::Snapshot : Mode::Verify, 1 << 8, 1 << 4);
            for (int step = 0; step < 300; ++step) {
                const auto page = rng() % PageCount;
                const auto address = Gpu(page, (rng() % 6) * 4);
                switch (rng() % 8) {
                case 0: case 1:
                    f.Upload(address, static_cast<Word>(rng()));
                    break;
                case 2:
                    f.Report(address & ~15ull, 16);
                    break;
                case 3:
                    f.Dispatch(page, rng());
                    break;
                case 4:
                    f.Draw();
                    break;
                default:
                    f.ReadWords(address, 1 + rng() % 4);
                    break;
                }
            }
            totals[run] = f.mech.Take();
        }
        CHECK(totals[0].hits == totals[1].hits);
        CHECK(totals[0].forwards == totals[1].forwards);
        CHECK(totals[0].misses == totals[1].misses);
        CHECK(totals[1].checks == totals[1].hits + totals[1].forwards);
        CHECK(totals[1].differences == 0);
    }
}

TEST_CASE("Macro read md: an entry to another engine is a dispatch, an unranged writer or nothing", "[macro-read-md]") {
    using Engine = VideoCommon::DrawPathStats::EngineClass;
    const auto after = [](Engine engine) {
        Front f(Mode::Snapshot);
        f.ReadWords(Gpu(1), 4);
        Md::NoteEngineEntry(f.mech, engine, 101);
        f.model.calls = {};
        f.ReadWords(Gpu(1), 4);
        return f.model.calls.drains == 1 ? f.mech.totals.misses : decltype(f.mech.totals.misses){};
    };
    CHECK(after(Engine::Maxwell3D)[static_cast<std::size_t>(Reason::Dispatch)] == 0);
    CHECK(after(Engine::Maxwell3D)[static_cast<std::size_t>(Reason::Unranged)] == 0);
    CHECK(after(Engine::Compute)[static_cast<std::size_t>(Reason::Dispatch)] == 1);
    for (const Engine engine : {Engine::Dma, Engine::TwoD, Engine::Other, Engine::Unknown}) {
        INFO(static_cast<int>(engine));
        CHECK(after(engine)[static_cast<std::size_t>(Reason::Unranged)] == 1);
    }
}

TEST_CASE("Macro read md: a semaphore of the puller is a ranged write of 4 or 16 bytes", "[macro-read-md]") {
    for (const std::uint64_t bytes : {4u, 16u}) {
        INFO(bytes);
        for (std::uint64_t word = 0; word < 4; ++word) {
            Front f(Mode::Snapshot);
            f.ReadWords(Gpu(1), 8);
            f.model.position = 101;
            Md::NoteSemaphoreWrite(f.mech, f.model, Gpu(1, 4), bytes, 101);
            f.model.calls = {};
            std::vector<Word> got(1);
            f.Read(Gpu(1, 4 + word * 4), got);
            CHECK((f.model.calls.drains == 1) == (word * 4 < bytes));
        }
    }
}

TEST_CASE("Macro read md: publish, take and the line", "[macro-read-md]") {
    Front f(Mode::Verify);
    f.ReadWords(Gpu(1), 4);                       // miss: no snapshot
    f.Upload(Gpu(1, 0), 1);
    f.Report(Gpu(1, 0x100), 16);
    f.ReadWords(Gpu(1), 1);                       // forward
    f.ReadWords(Gpu(1, 0x40), 2);                 // hit
    f.model.Send({Model::Entry::Store, Gpu(1, 0x50), 7, 0});
    f.ReadWords(Gpu(1, 0x4c), 3);                 // a hit whose candidate differs
    std::vector<Word> odd(1);
    f.Read(Gpu(1, 2), odd);                        // untranslated
    Md::Counters counters;
    Md::Publish(f.mech, counters);
    const Md::Totals t = Md::TakeCounters(counters);
    CHECK(t.reads == 5);
    CHECK(t.hits == 2);
    CHECK(t.forwards == 1);
    CHECK(t.untranslated == 1);
    CHECK(t.misses[static_cast<std::size_t>(Reason::NoSnapshot)] == 1);
    CHECK(t.checks == 3);
    CHECK(t.differences == 1);
    CHECK(t.differences_total == 1);
    CHECK(t.uploads == 1);
    CHECK(t.writes == 1);
    CHECK(t.pages == 1);
    CHECK(t.mode == Mode::Verify);
    const Md::Totals again = Md::TakeCounters(counters);
    CHECK(again.reads == 0);
    CHECK(again.pages == 1);
    CHECK(again.differences_total == 1);

    Md::Totals w;
    w.mode = Mode::Snapshot;
    w.reads = 1000;
    w.words = 2500;
    w.hits = 600;
    w.forwards = 100;
    w.untranslated = 30;
    w.misses[static_cast<std::size_t>(Reason::NoSnapshot)] = 10;
    w.misses[static_cast<std::size_t>(Reason::Generation)] = 20;
    w.misses[static_cast<std::size_t>(Reason::Unranged)] = 30;
    w.misses[static_cast<std::size_t>(Reason::Dispatch)] = 40;
    w.misses[static_cast<std::size_t>(Reason::Collision)] = 50;
    w.misses[static_cast<std::size_t>(Reason::Written)] = 120;
    w.misses[static_cast<std::size_t>(Reason::GpuWrittenPage)] = 60;
    w.misses[static_cast<std::size_t>(Reason::GpuWrittenUnfed)] = 90;
    w.written_during_drain = 50;
    w.uploads = 5000;
    w.writes = 70;
    w.unranged = 80;
    w.pages = 12;
    w.replaced = 3;
    w.checks = 700;
    w.differences = 4;
    w.differences_total = 9;
    const std::string line = Md::FormatMacroMd(w, 10.0);
    CHECK(line.rfind("Macro memory reads (MD, draw-path-plan 14.3; macro_memory_reads=snapshot): reads 100/s, 2.5 words each; "
                     "answered without the drain: hits 60/s, forwards 10/s; drained: misses 42/s (no snapshot 1/s, other "
                     "address space 2/s, unranged writer or host wait since 3/s, compute dispatch since 4/s, table collision "
                     "5/s, noted write that is not an upload over all the words 12/s, GPU-written page 6/s, GPU-written "
                     "pages not tracked (gpu_written_lists off) 9/s), not translatable, unaligned or empty 3/s; noted per s: "
                     "upload words 500/s, other ranged writes 7/s, unranged 8/s; drained reads whose pages became "
                     "GPU-written during the drain 5/s; snapshot pages 12 (3 replaced by another page)",
                     0) == 0);
    CHECK_FALSE(Contains(line, "verify:"));
    w.mode = Mode::Verify;
    const std::string verify = Md::FormatMacroMd(w, 10.0);
    CHECK(Contains(verify, "macro_memory_reads=verify"));
    CHECK(Contains(verify, "; verify: checks 70/s, reads with different words 4 in the window and 9 in the process"));
    CHECK(Contains(Md::FormatMacroMd(Md::Totals{}, 10.0), "reads 0/s, 0.0 words each"));
}

TEST_CASE("Macro read md: reset starts the positions again and keeps the process total", "[macro-read-md]") {
    Front f(Mode::Verify);
    f.ReadWords(Gpu(1), 4);
    f.model.Send({Model::Entry::Store, Gpu(1, 0x30), 99, 0});
    f.ReadWords(Gpu(1, 0x2c), 3);
    CHECK(f.mech.totals.differences_total == 1);
    f.mech.NoteUpload(f.model, Gpu(3), 1, 120);
    f.model.calls = {};
    f.mech.NoteUpload(f.model, Gpu(3), 1, 120);
    CHECK(f.model.calls.translations == 0); // the memo has the page
    f.mech.Reset();
    f.mech.NoteUpload(f.model, Gpu(3), 1, 120);
    CHECK(f.model.calls.translations == 1); // a new session translates again
    CHECK(f.mech.totals.reads == 0);
    CHECK(f.mech.totals.differences_total == 1);
    f.ReadWords(Gpu(1), 4);
    CHECK(f.mech.totals.misses[static_cast<std::size_t>(Reason::NoSnapshot)] == 1); // no snapshot any more
    CHECK(f.mech.totals.hits == 0);
}

// ---- docs/draw-path-plan.md 27 (C-3): the query of a write still queued at one word ----

TEST_CASE("Macro read md: a noted write is queued while its position is above the consumed one", "[macro-read-md]") {
    M::Tracker tracker(4, 4);
    constexpr std::uint64_t A = 0x8000'0010; // key A / 4, slot (A / 4) & 3 == 0
    CHECK(tracker.QueuedAt(A, 0) == M::QueuedWrite::None); // nothing noted
    tracker.NoteWrite(A, 4, 10);
    CHECK(tracker.QueuedAt(A, 9) == M::QueuedWrite::Exact);
    CHECK(tracker.QueuedAt(A, 10) == M::QueuedWrite::None); // the back ran the entry that ends at 10
    CHECK(tracker.QueuedAt(A, 11) == M::QueuedWrite::None);
    CHECK(tracker.QueuedAt(A + 4, 0) == M::QueuedWrite::None); // the next word: another, empty slot
    tracker.NoteUpload(A + 4, 7, 11);                          // an upload is a write too
    CHECK(tracker.QueuedAt(A + 4, 10) == M::QueuedWrite::Exact);
    CHECK(tracker.QueuedAt(A + 1, 9) == M::QueuedWrite::Exact); // a byte address inside the word is the word
}

TEST_CASE("Macro read md: a cell taken by another word above the consumed position is maybe, at or below it nothing",
          "[macro-read-md]") {
    M::Tracker tracker(4, 4);
    constexpr std::uint64_t A = 0x8000'0010;
    constexpr std::uint64_t B = A + 16; // the same slot of a 4-cell table
    tracker.NoteWrite(A, 4, 10);
    tracker.NoteWrite(B, 4, 12); // evicts the note of A
    CHECK(tracker.QueuedAt(B, 11) == M::QueuedWrite::Exact);
    CHECK(tracker.QueuedAt(A, 11) == M::QueuedWrite::Maybe); // A's note at 10 ran, but one in between could hide
    CHECK(tracker.QueuedAt(A, 9) == M::QueuedWrite::Maybe);  // A's own note is queued and hidden: never None
    // Positions only grow: the cell at 12 <= consumed means every note the slot held (A's at 10 too) ran.
    CHECK(tracker.QueuedAt(A, 12) == M::QueuedWrite::None);
    tracker.Reset();
    CHECK(tracker.QueuedAt(B, 0) == M::QueuedWrite::None);
}

TEST_CASE("Macro read md: the queued answer is never None while a write to the word is above the consumed position",
          "[macro-read-md]") {
    // The argument of Tracker::QueuedAt over random sequences in a small table: an oracle keeps every note.
    std::mt19937_64 rng{27};
    for (int round = 0; round < 200; ++round) {
        M::Tracker tracker(8, 4);
        std::vector<std::pair<std::uint64_t, std::uint64_t>> notes; // (word key, position)
        std::uint64_t position = 1;
        for (int step = 0; step < 40; ++step) {
            position += rng() % 3; // equal positions too: several notes of one entry
            const std::uint64_t key = rng() % 24;
            tracker.NoteWrite(key * 4, 4, position);
            notes.push_back({key, position});
        }
        for (std::uint64_t key = 0; key < 24; ++key) {
            for (std::uint64_t consumed = 0; consumed <= position + 1; ++consumed) {
                bool queued = false;
                for (const auto& [noted_key, noted_position] : notes) {
                    queued = queued || (noted_key == key && noted_position > consumed);
                }
                const M::QueuedWrite answer = tracker.QueuedAt(key * 4, consumed);
                INFO(round << " key " << key << " consumed " << consumed);
                if (queued) {
                    CHECK(answer != M::QueuedWrite::None);
                }
                if (answer == M::QueuedWrite::Exact) {
                    CHECK(queued);
                }
            }
        }
    }
}

TEST_CASE("Macro read md: the last dispatch and the last unranged writer are kept apart and reset", "[macro-read-md]") {
    M::Tracker tracker(4, 4);
    CHECK(tracker.LastDispatch() == 0);
    CHECK(tracker.LastUnranged() == 0);
    tracker.NoteDispatch(5);
    tracker.NoteUnranged(8);
    CHECK(tracker.LastDispatch() == 5);
    CHECK(tracker.LastUnranged() == 8);
    tracker.NoteDispatch(9);
    CHECK(tracker.LastDispatch() == 9);
    CHECK(tracker.LastUnranged() == 8);
    tracker.Reset();
    CHECK(tracker.LastDispatch() == 0);
    CHECK(tracker.LastUnranged() == 0);
}

TEST_CASE("Macro read md: the mechanism looks up a queued write by the device address of the GPU word", "[macro-read-md]") {
    Front f(Mode::Snapshot);
    f.Semaphore(Gpu(1, 4), 4); // position 101
    CHECK(f.mech.QueuedWriteAt(f.model, Gpu(1, 4), 100) == M::QueuedWrite::Exact);
    CHECK(f.mech.QueuedWriteAt(f.model, Gpu(1, 4), 101) == M::QueuedWrite::None);
    CHECK(f.mech.QueuedWriteAt(f.model, Gpu(1, 8), 100) == M::QueuedWrite::None);
    // Another GPU page mapped to the same device page sees the same note (the keys are device addresses).
    f.model.Map(6, f.model.device_of.at(1));
    CHECK(f.mech.QueuedWriteAt(f.model, Gpu(6, 4), 100) == M::QueuedWrite::Exact);
    // A word that cannot be looked up is maybe: unaligned, or a page that does not translate.
    CHECK(f.mech.QueuedWriteAt(f.model, Gpu(1, 6), 101) == M::QueuedWrite::Maybe);
    f.model.Unmap(2);
    CHECK(f.mech.QueuedWriteAt(f.model, Gpu(2, 4), 101) == M::QueuedWrite::Maybe);
    f.Dispatch(3, 1); // 102
    f.Unranged(3, 2); // 103
    CHECK(f.mech.LastDispatch() == 102);
    CHECK(f.mech.LastUnranged() == 103);
}

// ---- The miss reason "unranged writer or host wait since" explained (statistics only) ----

namespace {
using M::Source;
constexpr std::size_t Of(Source source) {
    return static_cast<std::size_t>(source);
}
/// A mechanism that publishes (statistics on), with a snapshot of the first 8 words of page 1 at position 100.
Front Stats(Mode mode = Mode::Snapshot) {
    Front f(mode, 1 << 10, 1 << 6, true);
    f.ReadWords(Gpu(1), 8);
    f.model.calls = {};
    (void)f.mech.Take();
    return f;
}
/// The miss Unranged of a read of the 8 words of page 1, after the notes the caller made.
void MissUnranged(Front& f) {
    std::vector<Word> words(8);
    CHECK(f.Read(Gpu(1), words));
    CHECK(f.model.calls.drains == 1);
    CHECK(f.mech.totals.misses[static_cast<std::size_t>(Reason::Unranged)] == 1);
}
std::uint64_t Sum(const std::array<std::uint64_t, M::SourceCount>& by) {
    std::uint64_t total = 0;
    for (const std::uint64_t value : by) {
        total += value;
    }
    return total;
}
} // namespace

TEST_CASE("Macro read md causes: each note counts its source with statistics on, none with them off", "[macro-read-md]") {
    using Engine = VideoCommon::DrawPathStats::EngineClass;
    for (const bool publish : {true, false}) {
        INFO(publish);
        Front f(Mode::Snapshot, 1 << 10, 1 << 6, publish);
        Md::NoteEngineEntry(f.mech, Engine::TwoD, 101);
        Md::NoteEngineEntry(f.mech, Engine::Dma, 102);
        Md::NoteEngineEntry(f.mech, Engine::Dma, 103);
        Md::NoteEngineEntry(f.mech, Engine::Other, 104);
        Md::NoteEngineEntry(f.mech, Engine::Unknown, 105);
        Md::NoteEngineEntry(f.mech, Engine::Compute, 106); // a dispatch: not unranged
        Md::NoteEngineEntry(f.mech, Engine::Maxwell3D, 107);
        f.mech.NoteHostWait(Source::HostWaitIdle);
        f.mech.NoteHostWait(Source::HostWaitListCut);
        f.mech.NoteHostWait(Source::HostWaitListCut);
        f.mech.NoteHostWait(Source::HostWait3DIdle);
        f.mech.NoteUnranged(108, Source::Defer);
        f.mech.NoteUnranged(109, Source::Unnoted3D);
        f.mech.NoteUnranged(110, Source::Inline3D);
        f.mech.NoteUnranged(111);
        f.mech.NoteUpload(f.model, Gpu(1, 2), 5, 112);   // unaligned
        f.model.Unmap(2);
        f.mech.NoteUpload(f.model, Gpu(2, 4), 5, 113);   // does not translate
        f.mech.NoteWrite(f.model, Gpu(2, 0), 16, 114);   // does not translate
        const auto& by = f.mech.totals.notes_by;
        CHECK(f.mech.totals.unranged == 16); // the merged counter is as before, statistics or not
        if (!publish) {
            CHECK(Sum(by) == 0);
            continue;
        }
        CHECK(by[Of(Source::Engine2D)] == 1);
        CHECK(by[Of(Source::EngineDma)] == 2);
        CHECK(by[Of(Source::EngineOther)] == 2);
        CHECK(by[Of(Source::HostWaitIdle)] == 1);
        CHECK(by[Of(Source::HostWaitListCut)] == 2);
        CHECK(by[Of(Source::HostWait3DIdle)] == 1);
        CHECK(by[Of(Source::Defer)] == 1);
        CHECK(by[Of(Source::Unnoted3D)] == 1);
        CHECK(by[Of(Source::Inline3D)] == 1);
        CHECK(by[Of(Source::Untagged)] == 1);
        CHECK(by[Of(Source::Untranslatable)] == 3);
        CHECK(Sum(by) == f.mech.totals.unranged);
    }
}

TEST_CASE("Macro read md causes: a miss is attributed to the latest note that dropped its snapshot, a host wait first",
          "[macro-read-md]") {
    using Engine = VideoCommon::DrawPathStats::EngineClass;
    const auto cause = [](Front& f) {
        MissUnranged(f);
        const auto& by = f.mech.totals.unranged_by;
        CHECK(Sum(by) == 1);
        return static_cast<Source>(std::find(by.begin(), by.end(), 1u) - by.begin());
    };
    {   // An unranged note alone: its source, kept per engine class.
        for (const auto& [engine, source] : {std::pair{Engine::TwoD, Source::Engine2D}, std::pair{Engine::Dma, Source::EngineDma},
                                             std::pair{Engine::Unknown, Source::EngineOther}}) {
            Front f = Stats();
            f.model.SendNothing();
            Md::NoteEngineEntry(f.mech, engine, f.model.position);
            CHECK(cause(f) == source);
            CHECK(f.mech.totals.unranged_both == 0);
        }
    }
    {   // A host wait alone (no entry: the position did not move).
        Front f = Stats();
        f.mech.NoteHostWait(Source::HostWaitListCut);
        CHECK(cause(f) == Source::HostWaitListCut);
        CHECK(f.mech.totals.unranged_both == 0);
    }
    {   // Two host waits: the latest.
        Front f = Stats();
        f.mech.NoteHostWait(Source::HostWaitListCut);
        f.mech.NoteHostWait(Source::HostWaitIdle);
        CHECK(cause(f) == Source::HostWaitIdle);
    }
    {   // Two unranged notes: the latest.
        Front f = Stats();
        f.model.SendNothing();
        f.mech.NoteUnranged(f.model.position, Source::Inline3D);
        f.model.SendNothing();
        f.mech.NoteUnranged(f.model.position, Source::Defer);
        CHECK(cause(f) == Source::Defer);
    }
    for (const bool wait_first : {true, false}) {
        INFO(wait_first);
        // Both since the snapshot, in either order: the host wait is counted, and "both".
        Front f = Stats();
        if (wait_first) {
            f.mech.NoteHostWait(Source::HostWaitIdle);
        }
        f.model.SendNothing();
        f.mech.NoteUnranged(f.model.position, Source::Defer);
        if (!wait_first) {
            f.mech.NoteHostWait(Source::HostWaitIdle);
        }
        CHECK(cause(f) == Source::HostWaitIdle);
        CHECK(f.mech.totals.unranged_both == 1);
    }
    {   // An unranged note at the snapshot's position was drained by it: only the host wait is since.
        Front f = Stats();
        f.mech.NoteUnranged(f.model.position, Source::Defer);
        f.mech.NoteHostWait(Source::HostWaitListCut);
        CHECK(cause(f) == Source::HostWaitListCut);
        CHECK(f.mech.totals.unranged_both == 0);
    }
    {   // The merged reason counts the same with the attribution.
        Front f = Stats();
        f.mech.NoteHostWait(Source::HostWaitIdle);
        MissUnranged(f);
        CHECK(f.mech.totals.misses[static_cast<std::size_t>(Reason::Unranged)] == Sum(f.mech.totals.unranged_by));
    }
}

// MDStat-B1: a stale or relaxed candidate that would come from memory is never read before the drain (the back thread may
// be writing those bytes); only the candidates forwarded from the uploads are compared.
TEST_CASE("Macro read md causes: the stale snapshot is compared with the drained words, before the drain",
          "[macro-read-md]") {
    const auto ceiling = [](const Front& f, Source source) {
        return std::pair{f.mech.totals.stale_same[Of(source)], f.mech.totals.stale_different[Of(source)]};
    };
    {   // Nothing changed the words: the drop was not needed for this read.
        Front f = Stats();
        f.model.SendNothing();
        f.mech.NoteUnranged(f.model.position, Source::Engine2D);
        MissUnranged(f);
        CHECK(ceiling(f, Source::Engine2D) == std::pair<std::uint64_t, std::uint64_t>{0, 0}); // from memory: not compared
        CHECK(f.mech.totals.stale_unread == 1);
        CHECK(f.model.calls.read_unsafe == 0); // neither the stale hit nor the what-if (RelaxedBefore) reads memory
        CHECK(f.mech.totals.stale_missing + f.mech.totals.stale_drains == 0);
    }
    {   // The unranged writer changed a word read: it lands at the drain, after the stale words were taken.
        Front f = Stats();
        f.model.Send({Model::Entry::Store, Gpu(1, 12), 0xdead, 0});
        f.mech.NoteUnranged(f.model.position, Source::Defer);
        const auto words = f.ReadWords(Gpu(1), 8);
        CHECK(words[3] == 0xdead);
        CHECK(ceiling(f, Source::Defer) == std::pair<std::uint64_t, std::uint64_t>{0, 0});
        CHECK(f.mech.totals.stale_unread == 1);
    }
    {   // A shader write made visible by a host wait: different, under the wait's source.
        Front f = Stats();
        f.model.Send({Model::Entry::Store, Gpu(1, 0), 0xbeef, 0});
        f.mech.NoteHostWait(Source::HostWaitListCut);
        MissUnranged(f);
        CHECK(ceiling(f, Source::HostWaitListCut) == std::pair<std::uint64_t, std::uint64_t>{0, 0});
        CHECK(f.mech.totals.stale_unread == 1);
    }
    {   // A write outside the words read: same.
        Front f = Stats();
        f.model.Send({Model::Entry::Store, Gpu(1, 0x100), 0xbeef, 0});
        f.mech.NoteHostWait(Source::HostWaitIdle);
        MissUnranged(f);
        CHECK(ceiling(f, Source::HostWaitIdle) == std::pair<std::uint64_t, std::uint64_t>{0, 0});
        CHECK(f.mech.totals.stale_unread == 1);
    }
    {   // The stale snapshots would have forwarded the uploads: the forward is the stale answer, not the memory.
        for (const bool right : {true, false}) {
            INFO(right);
            Front f = Stats();
            for (std::uint64_t word = 0; word < 8; ++word) {
                f.Upload(Gpu(1, word * 4), 0x500 + static_cast<Word>(word));
            }
            if (!right) { // an unranged writer that lands after the uploads, on a word read
                f.model.Send({Model::Entry::Store, Gpu(1, 4), 0x77, 0});
            } else {
                f.model.SendNothing();
            }
            f.mech.NoteUnranged(f.model.position, Source::Inline3D);
            MissUnranged(f);
            CHECK(f.model.calls.read_unsafe == 0);
            CHECK(ceiling(f, Source::Inline3D) ==
                  (right ? std::pair<std::uint64_t, std::uint64_t>{1, 0} : std::pair<std::uint64_t, std::uint64_t>{0, 1}));
        }
    }
    {   // A page read without a stale snapshot: nothing to compare (the first page's wait decided the reason).
        Front f = Stats();
        f.mech.NoteHostWait(Source::HostWaitIdle);
        std::vector<Word> across(4);
        CHECK(f.Read(Gpu(1, PageBytes - 8), across));
        CHECK(f.mech.totals.misses[static_cast<std::size_t>(Reason::Unranged)] == 1);
        CHECK(f.mech.totals.unranged_by[Of(Source::HostWaitIdle)] == 1);
        CHECK(f.mech.totals.stale_missing == 1);
        CHECK(ceiling(f, Source::HostWaitIdle) == std::pair<std::uint64_t, std::uint64_t>{0, 0});
        CHECK(f.model.calls.read_unsafe == 0);
    }
    {   // The stale snapshots would still miss for a later reason (a dispatch since): counted apart, not compared.
        Front f = Stats();
        f.Dispatch(5, 1);
        f.model.SendNothing();
        f.mech.NoteUnranged(f.model.position, Source::Defer);
        MissUnranged(f);
        CHECK(f.mech.totals.stale_drains == 1);
        CHECK(ceiling(f, Source::Defer) == std::pair<std::uint64_t, std::uint64_t>{0, 0});
        CHECK(f.model.calls.read_unsafe == 0); // no stale read, and no what-if read either (MDStat-B1)
    }
    {   // Other reasons are not explained: no attribution and no comparison.
        Front f = Stats();
        f.Dispatch(5, 1);
        std::vector<Word> words(8);
        CHECK(f.Read(Gpu(1), words));
        CHECK(Sum(f.mech.totals.unranged_by) == 0);
        CHECK(f.model.calls.read_unsafe == 0); // no stale read, and no what-if read either (MDStat-B1)
    }
    {   // The comparison does not keep the stale snapshot: the miss takes a new one, and the next read is a hit.
        Front f = Stats();
        f.mech.NoteHostWait(Source::HostWaitIdle);
        MissUnranged(f);
        f.model.calls = {};
        f.ReadWords(Gpu(1), 8);
        CHECK(f.model.calls.drains == 0);
    }
}

TEST_CASE("Macro read md causes: with statistics off nothing is attributed or compared", "[macro-read-md]") {
    Front f(Mode::Snapshot); // does not publish
    f.ReadWords(Gpu(1), 8);
    f.model.calls = {};
    f.model.Send({Model::Entry::Store, Gpu(1, 12), 0xdead, 0});
    f.mech.NoteUnranged(f.model.position, Source::Defer);
    MissUnranged(f);
    CHECK(f.model.calls.read_unsafe == 0); // no stale read: the miss path is the one of before
    CHECK(f.model.calls.read_safe == 1);
    CHECK(Sum(f.mech.totals.unranged_by) == 0);
    CHECK(Sum(f.mech.totals.stale_same) + Sum(f.mech.totals.stale_different) == 0);
    CHECK(f.mech.totals.stale_missing + f.mech.totals.stale_drains + f.mech.totals.unranged_both == 0);
}

TEST_CASE("Macro read md causes: statistics on and off answer and decide the same over random sequences",
          "[macro-read-md]") {
    std::uint64_t explained = 0, same = 0, different = 0;
    for (std::uint64_t seed = 1; seed <= 150; ++seed) {
        std::vector<std::vector<Word>> answers[2];
        Md::Totals totals[2];
        int drains[2]{};
        for (int run = 0; run < 2; ++run) {
            std::mt19937_64 rng{seed};
            const bool tiny = seed % 4 == 0;
            Front f(seed % 3 == 0 ? Mode::Verify : Mode::Snapshot, tiny ? 16 : 1 << 10, tiny ? 4 : 1 << 6, run == 1);
            for (int step = 0; step < 300; ++step) {
                const auto page = rng() % PageCount;
                const auto address = Gpu(page, (rng() % 6) * 4);
                switch (rng() % 12) {
                case 0: case 1:
                    f.Upload(address, static_cast<Word>(rng()));
                    break;
                case 2:
                    f.Report(address & ~15ull, 16);
                    break;
                case 3:
                    f.Dispatch(page, rng());
                    break;
                case 4: { // an unranged writer that may write nothing the reads see, with a source
                    const auto source = static_cast<Source>(rng() % M::SourceCount);
                    if (rng() % 2 == 0) {
                        f.model.Send({Model::Entry::Store, address, static_cast<Word>(rng()), 0});
                    } else {
                        f.model.SendNothing();
                    }
                    f.mech.NoteUnranged(f.model.position, source);
                    break;
                }
                case 5: // a host wait, with or without a shader write before it
                    if (rng() % 2 == 0) {
                        f.model.Send({Model::Entry::Store, address, static_cast<Word>(rng()), 0});
                    }
                    f.mech.NoteHostWait(rng() % 2 == 0 ? Source::HostWaitListCut : Source::HostWaitIdle);
                    break;
                case 6:
                    f.Draw();
                    break;
                default: {
                    const auto count = 1 + rng() % 6;
                    const auto at = rng() % 4 == 0 ? Gpu(page % (PageCount - 1), PageBytes - 8) : address;
                    const auto expected = f.model.Expected(at, count);
                    auto got = f.ReadWords(at, count);
                    REQUIRE(got == expected);
                    answers[run].push_back(std::move(got));
                    break;
                }
                }
            }
            drains[run] = f.model.calls.drains;
            totals[run] = f.mech.Take();
        }
        CHECK(answers[0] == answers[1]);
        CHECK(drains[0] == drains[1]);
        CHECK(totals[0].hits == totals[1].hits);
        CHECK(totals[0].forwards == totals[1].forwards);
        CHECK(totals[0].misses == totals[1].misses);
        CHECK(totals[0].unranged == totals[1].unranged);
        CHECK(totals[0].differences == 0);
        CHECK(totals[1].differences == 0);
        // Off: nothing explained. On: every miss Unranged has one source and one outcome.
        CHECK(Sum(totals[0].unranged_by) + Sum(totals[0].notes_by) == 0);
        const auto& on = totals[1];
        const auto unranged = on.misses[static_cast<std::size_t>(Reason::Unranged)];
        CHECK(Sum(on.unranged_by) == unranged);
        CHECK(Sum(on.stale_same) + Sum(on.stale_different) + on.stale_missing + on.stale_drains + on.stale_unread ==
              unranged);
        CHECK(Sum(on.notes_by) == on.unranged);
        CHECK((on.unranged_by[Of(Source::Untagged)] == 0 || on.notes_by[Of(Source::Untagged)] != 0));
        explained += unranged;
        same += Sum(on.stale_same);
        different += Sum(on.stale_different);
    }
    // The sequences reach the comparison of the forwarded stale words (the memory ones are not read: MDStat-B1).
    INFO(explained << " explained, " << same << " same, " << different << " different");
    CHECK(explained > 500);
    CHECK(same > 10);
}

TEST_CASE("Macro read md causes: publish, take and the line", "[macro-read-md]") {
    Front f = Stats();
    f.mech.NoteHostWait(Source::HostWaitListCut);
    MissUnranged(f);                                 // from memory: not compared, list cut
    f.model.Send({Model::Entry::Store, Gpu(1, 0), 0xdead, 0});
    f.mech.NoteUnranged(f.model.position, Source::EngineDma);
    f.ReadWords(Gpu(1), 8);                          // from memory: not compared, DMA engine
    CHECK(f.model.calls.drains == 2);
    Md::Counters counters;
    Md::Publish(f.mech, counters);
    const Md::Totals t = Md::TakeCounters(counters);
    CHECK(t.notes_by[Of(Source::HostWaitListCut)] == 1);
    CHECK(t.notes_by[Of(Source::EngineDma)] == 1);
    CHECK(t.unranged_by[Of(Source::HostWaitListCut)] == 1);
    CHECK(t.unranged_by[Of(Source::EngineDma)] == 1);
    CHECK(Sum(t.stale_same) + Sum(t.stale_different) == 0);
    {   // The forwarded stale words are still compared, and published by source (MDStat-B1: only the memory ones are not).
        Md::Counters forwarded;
        for (const bool right : {true, false}) {
            Front g = Stats();
            for (std::uint64_t word = 0; word < 8; ++word) {
                g.Upload(Gpu(1, word * 4), 0x500 + static_cast<Word>(word));
            }
            if (!right) {
                g.model.Send({Model::Entry::Store, Gpu(1, 4), 0x77, 0});
            } else {
                g.model.SendNothing();
            }
            g.mech.NoteUnranged(g.model.position, right ? Source::Inline3D : Source::EngineDma);
            MissUnranged(g);
            Md::Publish(g.mech, forwarded);
        }
        const Md::Totals u = Md::TakeCounters(forwarded);
        CHECK(u.stale_same[Of(Source::Inline3D)] == 1);
        CHECK(u.stale_different[Of(Source::EngineDma)] == 1);
        CHECK(Sum(u.stale_same) + Sum(u.stale_different) == 2);
        CHECK(u.stale_unread == 0);
    }
    CHECK(t.stale_unread == 2);
    const Md::Totals again = Md::TakeCounters(counters);
    CHECK(Sum(again.notes_by) + Sum(again.unranged_by) + Sum(again.stale_same) + Sum(again.stale_different) +
              again.stale_unread == 0);

    Md::Totals w;
    for (std::size_t source = 0; source < M::SourceCount; ++source) {
        w.notes_by[source] = 10 * (source + 1);
        w.unranged_by[source] = 20 * (source + 1);
        w.stale_same[source] = 30 * (source + 1);
        w.stale_different[source] = 40 * (source + 1);
    }
    w.unranged_both = 50;
    w.stale_missing = 60;
    w.stale_drains = 70;
    w.stale_unread = 80;
    const std::string line = Md::FormatMacroMdCauses(w, 10.0);
    CHECK(line ==
          "Macro memory reads by cause (MD, draw-path-plan 14.3; statistics only): unranged notes and host waits per s: "
          "puller wait for idle 1/s, 3D wait_for_idle 2/s, command list sync 3/s, 2D engine 4/s, DMA engine 5/s, other "
          "engine 6/s, deferred unranged call 7/s, 3D entry not noted 8/s, 3D launch_dma or inline_data 9/s, unaligned or "
          "untranslatable write 10/s, untagged 11/s; misses unranged writer or host wait since, by the latest that dropped "
          "the snapshot: puller wait for idle 2/s, 3D wait_for_idle 4/s, command list sync 6/s, 2D engine 8/s, DMA engine "
          "10/s, other engine 12/s, deferred unranged call 14/s, 3D entry not noted 16/s, 3D launch_dma or inline_data "
          "18/s, unaligned or untranslatable write 20/s, untagged 22/s; of those with a host wait and an unranged note "
          "since 5/s; the stale snapshot would have answered the same or different words: puller wait for idle 3/s same "
          "4/s different, 3D wait_for_idle 6/s same 8/s different, command list sync 9/s same 12/s different, 2D engine "
          "12/s same 16/s different, DMA engine 15/s same 20/s different, other engine 18/s same 24/s different, deferred "
          "unranged call 21/s same 28/s different, 3D entry not noted 24/s same 32/s different, 3D launch_dma or "
          "inline_data 27/s same 36/s different, unaligned or untranslatable write 30/s same 40/s different, untagged "
          "33/s same 44/s different; no stale snapshot 6/s, stale snapshot would still drain 7/s, "
          "stale words from memory not read (the back may be writing them) 8/s");
}

// ---- The what-if of relaxed rules (statistics only): first blocker, page class, truth ----

namespace {
using Compute = VideoCommon::ComputeEntryClass::Class;
using M::Blocker;
using Md::BlockerCount;
using Md::PageClass;
using Md::PageClassCount;
constexpr std::size_t Of(Blocker blocker) {
    return static_cast<std::size_t>(blocker);
}
/// A compute engine entry as the split notes it: the dispatch of every compute entry, then its class (statistics on).
/// A launch or an upload scatters into `page` when the back runs it; the others write nothing.
void ComputeEntry(Front& f, Compute entry, std::uint64_t page = 1, std::uint64_t seed = 7) {
    if (entry == Compute::Launch || entry == Compute::UploadData) {
        f.model.Send({Model::Entry::Scatter, page, 0, seed});
    } else {
        f.model.SendNothing();
    }
    Md::NoteEngineEntry(f.mech, VideoCommon::DrawPathStats::EngineClass::Compute, f.model.position);
    if (f.mech.Publishes()) {
        f.mech.NoteComputeEntry(entry, f.model.position);
    }
}
/// The counts of one blocker: {same, different} summed over the page classes.
std::pair<std::uint64_t, std::uint64_t> Outcome(const Md::Totals& t, Blocker blocker) {
    std::pair<std::uint64_t, std::uint64_t> sum{};
    for (const auto& page : t.relaxed[Of(blocker)]) {
        sum.first += page[0];
        sum.second += page[1];
    }
    return sum;
}
/// The counts of one blocker not compared (the candidate would come from memory: MDStat-B1), over the page classes.
std::uint64_t NotCompared(const Md::Totals& t, Blocker blocker) {
    std::uint64_t sum = 0;
    for (const auto& page : t.relaxed[Of(blocker)]) {
        sum += page[Md::RelaxedNotCompared];
    }
    return sum;
}
/// The one blocker counted (the caller made exactly one complete miss).
Blocker OnlyBlocker(const Md::Totals& t) {
    std::size_t found = BlockerCount;
    std::uint64_t total = 0;
    for (std::size_t blocker = 0; blocker < BlockerCount; ++blocker) {
        const auto [same, different] = Outcome(t, static_cast<Blocker>(blocker));
        total += same + different + NotCompared(t, static_cast<Blocker>(blocker));
        if (same + different + NotCompared(t, static_cast<Blocker>(blocker)) != 0) {
            found = blocker;
        }
    }
    CHECK(total == 1);
    return static_cast<Blocker>(found);
}
/// A read of the 8 words of page 1 that misses (whatever the reason), and its first blocker under the relaxed rules.
Blocker MissBlocker(Front& f) {
    std::vector<Word> words(8);
    CHECK(f.Read(Gpu(1), words));
    CHECK(f.model.calls.drains == 1);
    CHECK(f.mech.totals.relaxed_complete == 1);
    return OnlyBlocker(f.mech.totals);
}
using Pair = std::pair<std::uint64_t, std::uint64_t>;
} // namespace

TEST_CASE("Macro read md what-if: compute entries are counted by class, and only with statistics on", "[macro-read-md]") {
    for (const bool publish : {true, false}) {
        INFO(publish);
        Front f(Mode::Snapshot, 1 << 10, 1 << 6, publish);
        ComputeEntry(f, Compute::Launch);
        ComputeEntry(f, Compute::UploadData);
        ComputeEntry(f, Compute::UploadData);
        ComputeEntry(f, Compute::Report);
        ComputeEntry(f, Compute::Other);
        ComputeEntry(f, Compute::Other);
        ComputeEntry(f, Compute::Other);
        const auto& by = f.mech.totals.compute_entries;
        CHECK(f.mech.LastDispatch() == f.model.position); // every entry is still a dispatch for the decision
        if (!publish) {
            CHECK(by == std::array<std::uint64_t, 4>{});
            continue;
        }
        CHECK(by == std::array<std::uint64_t, 4>{1, 2, 1, 3});
    }
}

TEST_CASE("Macro read md what-if: the first blocker, in order", "[macro-read-md]") {
    {   // A host wait alone: answerable.
        Front f = Stats();
        f.mech.NoteHostWait(Source::HostWaitIdle);
        CHECK(MissBlocker(f) == Blocker::None);
        CHECK(f.mech.totals.misses[static_cast<std::size_t>(Reason::Unranged)] == 1);
    }
    {   // The compute macro's flushes (Defer) and compute entries that are not launches or uploads: answerable.
        Front f = Stats();
        f.model.SendNothing();
        f.mech.NoteUnranged(f.model.position, Source::Defer);
        ComputeEntry(f, Compute::Other);
        ComputeEntry(f, Compute::Report);
        f.model.SendNothing();
        f.mech.NoteUnranged(f.model.position, Source::Defer);
        CHECK(MissBlocker(f) == Blocker::None);
    }
    {   // A compute entry that is not a launch: the decision misses as a dispatch, the what-if answers.
        Front f = Stats();
        ComputeEntry(f, Compute::Other);
        CHECK(MissBlocker(f) == Blocker::None);
        CHECK(f.mech.totals.misses[static_cast<std::size_t>(Reason::Dispatch)] == 1);
    }
    for (const auto source : {Source::Inline3D, Source::EngineDma, Source::Unnoted3D, Source::Untranslatable,
                              Source::Untagged}) {
        INFO(static_cast<int>(source)); // every unranged source other than Defer still drops
        Front f = Stats();
        f.model.SendNothing();
        f.mech.NoteUnranged(f.model.position, source);
        CHECK(MissBlocker(f) == Blocker::UnrangedOther);
    }
    {   // An inline upload of the compute engine.
        Front f = Stats();
        ComputeEntry(f, Compute::UploadData, 5);
        CHECK(MissBlocker(f) == Blocker::Upload);
    }
    {   // A launch the back has not run (consumed below it), and one it ran (consumed at or above it).
        for (const std::uint64_t behind : {1, 0}) {
            INFO(behind);
            Front f = Stats();
            ComputeEntry(f, Compute::Launch, 5);
            f.model.consumed = f.model.position - behind;
            CHECK(MissBlocker(f) == (behind != 0 ? Blocker::LaunchQueued : Blocker::LaunchRan));
            CHECK(f.model.calls.consumed == 1); // sampled once, before the drain
        }
    }
    {   // The newest launch decides queued or ran.
        Front f = Stats();
        ComputeEntry(f, Compute::Launch, 5);
        const std::uint64_t first = f.model.position;
        ComputeEntry(f, Compute::Launch, 5);
        f.model.consumed = first;
        CHECK(MissBlocker(f) == Blocker::LaunchQueued);
    }
    {   // Written: a report on the words read since the snapshot.
        Front f = Stats();
        f.Report(Gpu(1, 16), 16);
        CHECK(MissBlocker(f) == Blocker::Written);
    }
    {   // An upload over some of the words only: written.
        Front f = Stats();
        f.Upload(Gpu(1, 0), 5);
        f.mech.NoteHostWait(Source::HostWaitIdle);
        CHECK(MissBlocker(f) == Blocker::Written);
    }
    {   // The order: written before other unranged, before upload, before launch.
        Front f = Stats();
        ComputeEntry(f, Compute::Launch, 5);
        ComputeEntry(f, Compute::UploadData, 5);
        f.model.SendNothing();
        f.mech.NoteUnranged(f.model.position, Source::Inline3D);
        f.Report(Gpu(1, 0), 16);
        CHECK(MissBlocker(f) == Blocker::Written);
    }
    {
        Front f = Stats();
        ComputeEntry(f, Compute::Launch, 5);
        ComputeEntry(f, Compute::UploadData, 5);
        f.model.SendNothing();
        f.mech.NoteUnranged(f.model.position, Source::Inline3D);
        CHECK(MissBlocker(f) == Blocker::UnrangedOther);
    }
    {
        Front f = Stats();
        ComputeEntry(f, Compute::UploadData, 5);
        ComputeEntry(f, Compute::Launch, 5);
        CHECK(MissBlocker(f) == Blocker::Upload);
    }
    {   // A Defer note after another source does not hide it.
        Front f = Stats();
        f.model.SendNothing();
        f.mech.NoteUnranged(f.model.position, Source::Inline3D);
        f.model.SendNothing();
        f.mech.NoteUnranged(f.model.position, Source::Defer);
        CHECK(MissBlocker(f) == Blocker::UnrangedOther);
    }
    {   // Notes at the snapshot's position were drained by it: not since.
        Front f(Mode::Snapshot, 1 << 10, 1 << 6, true);
        f.model.SendNothing();
        f.mech.NoteUnranged(f.model.position, Source::Inline3D);
        ComputeEntry(f, Compute::Launch, 5);
        ComputeEntry(f, Compute::UploadData, 5);
        f.ReadWords(Gpu(1), 8); // the snapshot, at the position of the last note
        f.model.calls = {};
        (void)f.mech.Take();
        f.mech.NoteHostWait(Source::HostWaitIdle);
        CHECK(MissBlocker(f) == Blocker::None);
    }
    {   // An unranged note exactly at the snapshot's position (nothing newer): drained by it, not a blocker. Kept here
        // because the random sequences no longer compare the memory words (MDStat-B1) and cannot tell it by a difference.
        Front f(Mode::Snapshot, 1 << 10, 1 << 6, true);
        f.model.SendNothing();
        f.mech.NoteUnranged(f.model.position, Source::Inline3D);
        f.ReadWords(Gpu(1), 8);
        f.model.calls = {};
        (void)f.mech.Take();
        f.mech.NoteHostWait(Source::HostWaitIdle);
        CHECK(MissBlocker(f) == Blocker::None);
    }
}

TEST_CASE("Macro read md what-if: a reset forgets the positions of the notes (a new ring)", "[macro-read-md]") {
    Front f(Mode::Snapshot, 1 << 10, 1 << 6, true);
    f.model.position = 200;
    ComputeEntry(f, Compute::Launch);
    ComputeEntry(f, Compute::UploadData);
    f.model.SendNothing();
    f.mech.NoteUnranged(f.model.position, Source::Inline3D);
    f.mech.Reset();
    f.model.position = 1; // positions begin again
    f.ReadWords(Gpu(1), 8);
    f.model.calls = {};
    (void)f.mech.Take();
    f.mech.NoteHostWait(Source::HostWaitIdle);
    CHECK(MissBlocker(f) == Blocker::None);
}

TEST_CASE("Macro read md what-if: the page class, the truth and the pages the drain made GPU-written", "[macro-read-md]") {
    const auto device_page = [](Front& f, std::uint64_t page) { return f.model.DeviceAddress(Gpu(page)); };
    {   // Nothing changed the words: same, plain.
        Front f = Stats();
        f.mech.NoteHostWait(Source::HostWaitIdle);
        MissBlocker(f);
        CHECK(f.mech.totals.relaxed[Of(Blocker::None)][0] == std::array<std::uint64_t, 3>{0, 0, 1});
        CHECK(f.model.calls.read_unsafe == 0); // MDStat-B1: neither the stale hit nor the what-if reads memory
    }
    {   // The ignored note did write a word read: different (the candidate is taken before the drain).
        Front f = Stats();
        f.model.Send({Model::Entry::Store, Gpu(1, 12), 0xdead, 0});
        f.mech.NoteUnranged(f.model.position, Source::Defer);
        CHECK(f.ReadWords(Gpu(1), 8)[3] == 0xdead);
        CHECK(OnlyBlocker(f.mech.totals) == Blocker::None);
        CHECK(NotCompared(f.mech.totals, Blocker::None) == 1); // from memory: not compared (MDStat-B1)
    }
    {   // A launch the back already ran, whose write is in memory before the drain: same.
        Front f = Stats();
        ComputeEntry(f, Compute::Launch, 1);
        f.model.Drain(); // the back ran it (consumed moves to the position)
        f.model.calls = {};
        CHECK(MissBlocker(f) == Blocker::LaunchRan);
        CHECK(NotCompared(f.mech.totals, Blocker::LaunchRan) == 1);
    }
    {   // Forwardable under the written rules: the forwarded words are the candidate, not the memory.
        for (const bool right : {true, false}) {
            INFO(right);
            Front f = Stats();
            for (std::uint64_t word = 0; word < 8; ++word) {
                f.Upload(Gpu(1, word * 4), 0x500 + static_cast<Word>(word));
            }
            if (!right) {
                f.model.Send({Model::Entry::Store, Gpu(1, 4), 0x77, 0}); // lands after the uploads
                f.mech.NoteUnranged(f.model.position, Source::Defer);
            } else {
                f.mech.NoteHostWait(Source::HostWaitIdle);
            }
            CHECK(MissBlocker(f) == Blocker::None);
            CHECK(f.model.calls.read_unsafe == 0);
            CHECK(Outcome(f.mech.totals, Blocker::None) == (right ? Pair{1, 0} : Pair{0, 1}));
        }
    }
    {   // A page that received a report (not on the words read) is a report page, for good.
        Front f = Stats();
        f.Report(Gpu(1, 0x100), 16);
        f.mech.NoteHostWait(Source::HostWaitIdle);
        MissBlocker(f);
        CHECK(f.mech.totals.relaxed[Of(Blocker::None)][static_cast<std::size_t>(PageClass::Report)] ==
              std::array<std::uint64_t, 3>{0, 0, 1});
        (void)f.mech.Take();
        f.model.calls = {};
        f.mech.NoteHostWait(Source::HostWaitIdle);
        MissBlocker(f);
        CHECK(f.mech.totals.relaxed[Of(Blocker::None)][static_cast<std::size_t>(PageClass::Report)][Md::RelaxedNotCompared] == 1);
    }
    {   // A report on another device page does not make the read's page a report page (at an offset whose cells are not
        // the words read: a collision would be written).
        Front f = Stats();
        f.Report(Gpu(2, 0x100), 16);
        f.mech.NoteHostWait(Source::HostWaitIdle);
        MissBlocker(f);
        CHECK(f.mech.totals.relaxed[Of(Blocker::None)][static_cast<std::size_t>(PageClass::Plain)][Md::RelaxedNotCompared] == 1);
        CHECK(f.mech.totals.became_gpu_written == 0); // no bit set by the drain
    }
    {   // The GPU-written bit wins over a report, and is read by device page.
        Front f = Stats();
        f.Report(Gpu(1, 0x100), 16);
        f.model.gpu_written.insert(device_page(f, 1));
        f.mech.NoteHostWait(Source::HostWaitIdle);
        MissBlocker(f);
        CHECK(f.mech.totals.relaxed[Of(Blocker::None)][static_cast<std::size_t>(PageClass::GpuWritten)][Md::RelaxedNotCompared] == 1);
        CHECK(f.mech.totals.became_gpu_written == 0);
    }
    {   // The GPU-written bit of a GPU page number, not of its device page: plain.
        Front f = Stats();
        f.model.gpu_written.insert(Gpu(1));
        f.model.gpu_written.insert(DeviceBase + 1 * PageBytes);
        REQUIRE(device_page(f, 1) != DeviceBase + 1 * PageBytes);
        f.mech.NoteHostWait(Source::HostWaitIdle);
        MissBlocker(f);
        CHECK(f.mech.totals.relaxed[Of(Blocker::None)][static_cast<std::size_t>(PageClass::Plain)][Md::RelaxedNotCompared] == 1);
    }
    {   // The drain sets the bit: sampled before it, plain; counted as a page that became GPU-written.
        Front f = Stats();
        f.model.written_at_drain.insert(device_page(f, 1));
        f.mech.NoteHostWait(Source::HostWaitIdle);
        MissBlocker(f);
        CHECK(f.mech.totals.relaxed[Of(Blocker::None)][static_cast<std::size_t>(PageClass::Plain)][Md::RelaxedNotCompared] == 1);
        CHECK(f.mech.totals.became_gpu_written == 1);
    }
    {   // A read over two pages: the class of any page; the second page's bit set at the drain counts.
        Front f(Mode::Snapshot, 1 << 10, 1 << 6, true);
        f.ReadWords(Gpu(3, PageBytes - 8), 4);
        (void)f.mech.Take();
        f.model.calls = {};
        f.model.written_at_drain.insert(device_page(f, 4));
        f.mech.NoteHostWait(Source::HostWaitIdle);
        f.ReadWords(Gpu(3, PageBytes - 8), 4);
        CHECK(f.mech.totals.relaxed[Of(Blocker::None)][static_cast<std::size_t>(PageClass::Plain)][Md::RelaxedNotCompared] == 1);
        CHECK(f.mech.totals.became_gpu_written == 1);
        (void)f.mech.Take();
        f.mech.NoteHostWait(Source::HostWaitIdle);
        f.ReadWords(Gpu(3, PageBytes - 8), 4);
        CHECK(f.mech.totals.relaxed[Of(Blocker::None)][static_cast<std::size_t>(PageClass::GpuWritten)][Md::RelaxedNotCompared] == 1);
        CHECK(f.mech.totals.became_gpu_written == 0);
    }
    {   // A page read without a snapshot: counted apart, nothing classified or compared.
        Front f = Stats();
        std::vector<Word> across(4);
        CHECK(f.Read(Gpu(1, PageBytes - 8), across));
        CHECK(f.mech.totals.relaxed_incomplete == 1);
        CHECK(f.mech.totals.relaxed_complete == 0);
        CHECK(f.mech.totals.relaxed == decltype(f.mech.totals.relaxed){});
        CHECK(f.model.calls.read_unsafe == 0);
        CHECK(f.model.calls.consumed == 0);
    }
    {   // Another address space: incomplete too.
        Front f = Stats();
        f.model.space = 2;
        std::vector<Word> words(8);
        CHECK(f.Read(Gpu(1), words));
        CHECK(f.mech.totals.relaxed_incomplete == 1);
    }
    {   // Hits are not counted: only misses.
        Front f = Stats();
        f.ReadWords(Gpu(1), 8);
        CHECK(f.mech.totals.relaxed_complete + f.mech.totals.relaxed_incomplete == 0);
    }
}

TEST_CASE("Macro read md what-if: with statistics off nothing is sampled or counted", "[macro-read-md]") {
    Front f(Mode::Snapshot); // does not publish
    f.ReadWords(Gpu(1), 8);
    f.model.calls = {};
    f.Report(Gpu(1, 0x100), 16);
    ComputeEntry(f, Compute::Launch);
    f.mech.NoteHostWait(Source::HostWaitIdle);
    std::vector<Word> words(8);
    CHECK(f.Read(Gpu(1), words));
    CHECK(f.model.calls.drains == 1);
    CHECK(f.model.calls.read_unsafe == 0);
    CHECK(f.model.calls.consumed == 0);
    CHECK(f.model.calls.gpu_written == 2); // MD-B1: the bits before and after the drain, always on (not the what-if)
    CHECK(f.mech.totals.relaxed_complete + f.mech.totals.relaxed_incomplete + f.mech.totals.became_gpu_written == 0);
    CHECK(f.mech.totals.relaxed == decltype(f.mech.totals.relaxed){});
    // The report page set is filled only while publishing: a mechanism that later published would not see it.
    CHECK_FALSE(f.mech.ReportPage(f.model.DeviceAddress(Gpu(1)) / PageBytes));
}

TEST_CASE("Macro read md what-if: over random sequences, on and off decide the same, every miss is classified once, and "
          "what the relaxed rules answer is right when the notes they ignore write nothing",
          "[macro-read-md]") {
    std::uint64_t answerable = 0, queued = 0, queued_different = 0, ran = 0, other = 0;
    for (std::uint64_t seed = 1; seed <= 150; ++seed) {
        std::vector<std::vector<Word>> answers[2];
        Md::Totals totals[2];
        int drains[2]{};
        for (int run = 0; run < 2; ++run) {
            std::mt19937_64 rng{seed};
            const bool tiny = seed % 4 == 0;
            Front f(seed % 3 == 0 ? Mode::Verify : Mode::Snapshot, tiny ? 16 : 1 << 10, tiny ? 4 : 1 << 6, run == 1);
            for (int step = 0; step < 300; ++step) {
                const auto page = rng() % PageCount;
                const auto address = Gpu(page, (rng() % 6) * 4);
                switch (rng() % 14) {
                case 0: case 1:
                    f.Upload(address, static_cast<Word>(rng()));
                    break;
                case 2:
                    f.Report(address & ~15ull, 16);
                    break;
                case 3: // a launch or an upload of the compute engine: writes
                    ComputeEntry(f, rng() % 2 == 0 ? Compute::Launch : Compute::UploadData, page, rng());
                    break;
                case 4: // the compute entries the relaxed rules ignore: write nothing
                    ComputeEntry(f, rng() % 2 == 0 ? Compute::Other : Compute::Report);
                    break;
                case 5: { // an unranged writer; Defer writes nothing (the premise of the relaxed rules)
                    const auto source = static_cast<Source>(rng() % M::SourceCount);
                    if (source != Source::Defer && rng() % 2 == 0) {
                        f.model.Send({Model::Entry::Store, address, static_cast<Word>(rng()), 0});
                    } else {
                        f.model.SendNothing();
                    }
                    f.mech.NoteUnranged(f.model.position, source);
                    break;
                }
                case 6: // a host wait with no shader write before it (the premise again)
                    f.mech.NoteHostWait(rng() % 2 == 0 ? Source::HostWaitListCut : Source::HostWaitIdle);
                    break;
                case 7: // the back runs the queue on its own (consumed moves up)
                    f.model.Drain();
                    break;
                case 8:
                    f.model.gpu_written.insert(f.model.DeviceAddress(Gpu(page)));
                    break;
                default: {
                    const auto count = 1 + rng() % 6;
                    const auto at = rng() % 4 == 0 ? Gpu(page % (PageCount - 1), PageBytes - 8) : address;
                    const auto expected = f.model.Expected(at, count);
                    auto got = f.ReadWords(at, count);
                    REQUIRE(got == expected);
                    answers[run].push_back(std::move(got));
                    break;
                }
                }
            }
            drains[run] = f.model.calls.drains;
            totals[run] = f.mech.Take();
            if (run == 0) {
                CHECK(f.model.calls.consumed == 0);
            }
        }
        CHECK(answers[0] == answers[1]);
        CHECK(drains[0] == drains[1]);
        CHECK(totals[0].hits == totals[1].hits);
        CHECK(totals[0].forwards == totals[1].forwards);
        CHECK(totals[0].misses == totals[1].misses);
        CHECK(totals[0].differences + totals[1].differences == 0);
        CHECK(totals[0].relaxed_complete + totals[0].relaxed_incomplete == 0);
        const auto& on = totals[1];
        std::uint64_t misses = 0;
        for (const auto value : on.misses) {
            misses += value;
        }
        CHECK(on.relaxed_complete + on.relaxed_incomplete == misses);
        std::uint64_t classified = 0;
        for (std::size_t blocker = 0; blocker < BlockerCount; ++blocker) {
            const auto [same, different] = Outcome(on, static_cast<Blocker>(blocker));
            classified += same + different + NotCompared(on, static_cast<Blocker>(blocker));
        }
        CHECK(classified == on.relaxed_complete);
        // The notes the relaxed rules ignore wrote nothing here: whatever they answer is the drained words. And the model
        // has no caches: what a launch the back ran wrote is in memory before the drain.
        CHECK(Outcome(on, Blocker::None).second == 0);
        CHECK(Outcome(on, Blocker::LaunchRan).second == 0);
        // MDStat-B1: a candidate from memory is not read before the drain, so it is not compared; only forwarded
        // uploads are (their comparison is the "right" above).
        const auto seen = [&](Blocker b) {
            return Outcome(on, b).first + Outcome(on, b).second + NotCompared(on, b);
        };
        answerable += seen(Blocker::None);
        queued += seen(Blocker::LaunchQueued);
        ran += seen(Blocker::LaunchRan);
        queued_different += NotCompared(on, Blocker::LaunchQueued);
        other += seen(Blocker::Written) + seen(Blocker::UnrangedOther) + seen(Blocker::Upload);
    }
    INFO(answerable << " answerable, " << queued << " launch queued (" << queued_different << " not compared), " << ran
                    << " launch ran, " << other << " other");
    CHECK(answerable > 200);
    CHECK(queued > 20);
    CHECK(queued_different > 0);
    CHECK(ran > 20);
    CHECK(other > 50);
}

TEST_CASE("Macro read md what-if: publish, take and the line", "[macro-read-md]") {
    Front f = Stats();
    ComputeEntry(f, Compute::Other);
    f.model.written_at_drain.insert(f.model.DeviceAddress(Gpu(1)));
    f.ReadWords(Gpu(1), 8); // none, plain, same; the page became GPU-written
    f.model.Send({Model::Entry::Store, Gpu(1, 4), 0xfeed, 0}); // a launch that writes a word read
    Md::NoteEngineEntry(f.mech, VideoCommon::DrawPathStats::EngineClass::Compute, f.model.position);
    f.mech.NoteComputeEntry(Compute::Launch, f.model.position);
    f.model.consumed = f.model.position - 1;
    CHECK(f.ReadWords(Gpu(1), 8)[1] == 0xfeed); // launch still queued, GPU-written page, different
    Md::Counters counters;
    Md::Publish(f.mech, counters);
    const Md::Totals t = Md::TakeCounters(counters);
    CHECK(t.compute_entries == std::array<std::uint64_t, 4>{1, 0, 0, 1});
    CHECK(t.relaxed_complete == 2);
    CHECK(t.relaxed[Of(Blocker::None)][static_cast<std::size_t>(PageClass::Plain)] == std::array<std::uint64_t, 3>{0, 0, 1});
    CHECK(t.relaxed[Of(Blocker::LaunchQueued)][static_cast<std::size_t>(PageClass::GpuWritten)] ==
          std::array<std::uint64_t, 3>{0, 0, 1}); // both from memory: not compared (MDStat-B1)
    CHECK(t.became_gpu_written == 1);
    const Md::Totals again = Md::TakeCounters(counters);
    CHECK(again.relaxed_complete + again.became_gpu_written == 0);
    CHECK(again.compute_entries == std::array<std::uint64_t, 4>{});
    CHECK(again.relaxed == decltype(again.relaxed){});

    Md::Totals w;
    w.compute_entries = {10, 20, 30, 40};
    w.relaxed_complete = 500;
    w.relaxed_incomplete = 60;
    for (std::size_t blocker = 0; blocker < BlockerCount; ++blocker) {
        for (std::size_t page = 0; page < PageClassCount; ++page) {
            const std::uint64_t base = 100 * (blocker + 1) + 10 * page;
            w.relaxed[blocker][page] = {base, base + 30, base + 60};
        }
    }
    w.became_gpu_written = 70;
    CHECK(Md::FormatMacroMdWhatIf(w, 10.0) ==
          "Macro memory reads what-if (MD, draw-path-plan 14.3; statistics only): compute entries per s: launch 1/s, "
          "upload data 2/s, report 3/s, other 4/s; misses with every page snapshotted 50/s (without 6/s); first blocker "
          "if host waits, the compute macro's flushes and non-launch compute entries did not drop snapshots: written "
          "126/s, other unranged writer 216/s, compute upload 306/s, launch still queued 396/s, launch already run 486/s, "
          "none 576/s; by page class, same/different/not compared (memory words are not read before the drain) than the drained read, per s: none: plain 60/63/66, report page 61/64/67, GPU-written page 62/65/68; launch already run: plain 50/53/56, report page 51/54/57, GPU-written page 52/55/58; "
          "launch still queued: plain 40/43/46, report page 41/44/47, GPU-written page 42/45/48; compute upload: plain 30/33/36, report page 31/34/37, GPU-written page 32/35/38; other unranged writer: plain 20/23/26, report page 21/24/27, GPU-written page 22/25/28; written: plain 10/13/16, report page 11/14/17, GPU-written page 12/15/18; pages that became GPU-written "
          "during the drain 7/s");
}

TEST_CASE("Macro read md MDStat-B1: a published miss whose candidate would come from memory reads no memory before the drain",
          "[macro-read-md]") {
    // A back that is still running a writer on the page: reading the bytes here would race it on the host.
    for (const Source source : {Source::Defer, Source::EngineDma, Source::HostWaitIdle}) {
        INFO(static_cast<int>(source));
        Front f = Stats();
        f.model.Send({Model::Entry::Store, Gpu(1, 12), 0xdead, 0});
        if (source == Source::HostWaitIdle) {
            f.mech.NoteHostWait(source);
        } else {
            f.mech.NoteUnranged(f.model.position, source);
        }
        const auto words = f.ReadWords(Gpu(1), 8);
        CHECK(words[3] == 0xdead); // the answer is the drained one
        CHECK(f.model.calls.drains == 1);
        CHECK(f.model.calls.read_unsafe == 0); // neither StaleCandidate nor RelaxedBefore touched the memory
        CHECK(f.mech.totals.stale_unread == 1);
        CHECK(f.mech.totals.stale_same[Of(source)] + f.mech.totals.stale_different[Of(source)] == 0);
        CHECK(f.mech.totals.relaxed_complete == 1);
        CHECK(NotCompared(f.mech.totals, OnlyBlocker(f.mech.totals)) == 1);
        CHECK(Outcome(f.mech.totals, OnlyBlocker(f.mech.totals)) == Pair{0, 0});
    }
    {   // A launch still queued (a relaxed blocker): classified, not compared, nothing read.
        Front f = Stats();
        ComputeEntry(f, Compute::Launch, 1);
        f.model.consumed = f.model.position - 1;
        f.model.calls = {};
        CHECK(MissBlocker(f) == Blocker::LaunchQueued);
        CHECK(f.model.calls.read_unsafe == 0);
        CHECK(NotCompared(f.mech.totals, Blocker::LaunchQueued) == 1);
    }
    {   // Forwarded candidates still compare (they never touch the memory), and are not counted as unread.
        Front f = Stats();
        for (std::uint64_t word = 0; word < 8; ++word) {
            f.Upload(Gpu(1, word * 4), 0x500 + static_cast<Word>(word));
        }
        f.model.SendNothing();
        f.mech.NoteUnranged(f.model.position, Source::Inline3D);
        MissUnranged(f);
        CHECK(f.model.calls.read_unsafe == 0);
        CHECK(f.mech.totals.stale_unread == 0);
        CHECK(f.mech.totals.stale_same[Of(Source::Inline3D)] == 1);
    }
    {   // The counter reaches the report and the line.
        Front f = Stats();
        f.mech.NoteHostWait(Source::HostWaitIdle);
        MissUnranged(f);
        Md::Counters counters;
        Md::Publish(f.mech, counters);
        const Md::Totals t = Md::TakeCounters(counters);
        CHECK(t.stale_unread == 1);
        CHECK(NotCompared(t, Blocker::None) == 1);
        CHECK(Md::FormatMacroMdCauses(t, 1.0).find("stale words from memory not read (the back may be writing them) 1/s") !=
              std::string::npos);
    }
}

// ---- MD-B1 (docs/draw-path-plan.md 28): writes of the GPU no note follows, guarded by the GPU-written page bits ----

namespace {
/// A draw whose storage buffer writes `value` at `gpu`: no note (draws drop nothing, 14.3 item 5); the back sets the
/// page's GPU-written bit when it records the binding, which the test does at once (the back ran ahead of the read).
void StorageWrite(Front& f, std::uint64_t gpu, Word value) {
    f.model.Send({Model::Entry::Store, gpu, value, 0});
    f.model.gpu_written.insert(f.model.DeviceAddress(gpu) & ~(PageBytes - 1));
}
std::uint64_t Missed(const Front& f, Reason reason) {
    return f.mech.totals.misses[static_cast<std::size_t>(reason)];
}
} // namespace

TEST_CASE("Macro read md MD-B1: a read of a GPU-written page drains, even with a valid snapshot and no note",
          "[macro-read-md]") {
    for (const Mode mode : {Mode::Snapshot, Mode::Verify}) {
        INFO(Md::ModeName(mode));
        Front f(mode);
        CHECK(f.ReadWords(Gpu(1), 8)[1] == f.model.memory[(f.model.DeviceAddress(Gpu(1, 4)) - DeviceBase) / 4]);
        f.model.calls = {};
        StorageWrite(f, Gpu(1, 4), 0xd0d0);
        CHECK(f.ReadWords(Gpu(1), 8)[1] == 0xd0d0); // the snapshot alone would have answered the old word
        CHECK(Missed(f, Reason::GpuWrittenPage) == 1);
        CHECK(f.model.calls.drains == 1);
        CHECK(f.model.calls.flushes == 1);
        CHECK(f.mech.totals.hits + f.mech.totals.checks == 0);
        // Every later read of the page drains too: the bit is sticky for the session.
        CHECK(f.ReadWords(Gpu(1, 0x40), 2).size() == 2);
        CHECK(Missed(f, Reason::GpuWrittenPage) == 2);
        CHECK(f.model.calls.drains == 2);
        // A page the GPU did not write still hits.
        f.ReadWords(Gpu(3), 4);
        f.ReadWords(Gpu(3), 4);
        CHECK(f.mech.totals.hits == 1);
    }
}

TEST_CASE("Macro read md MD-B1: the same read with the bit clear hits; the bit is read by device page, every page of the "
          "read",
          "[macro-read-md]") {
    Front f(Mode::Snapshot);
    f.ReadWords(Gpu(1), 8);
    f.model.calls = {};
    f.model.gpu_written.insert(Gpu(1));                    // a GPU page number as if it were a device page: not ours
    f.model.gpu_written.insert(DeviceBase + 1 * PageBytes); // device page 1 is GPU page 4's, not GPU page 1's
    CHECK(f.ReadWords(Gpu(1), 8).size() == 8);
    CHECK(f.mech.totals.hits == 1);
    CHECK(f.model.calls.drains == 0);
    CHECK(f.model.calls.gpu_written == 1); // one bit per page read, on the hit path
    // A read over two pages: the bit of the second page is enough.
    f.ReadWords(Gpu(3, PageBytes - 8), 4);
    f.model.gpu_written.insert(f.model.DeviceAddress(Gpu(4)));
    f.model.calls = {};
    f.ReadWords(Gpu(3, PageBytes - 8), 4);
    CHECK(Missed(f, Reason::GpuWrittenPage) == 1);
    CHECK(f.model.calls.drains == 1);
}

TEST_CASE("Macro read md MD-B1: a forwardable read of a GPU-written page drains too", "[macro-read-md]") {
    for (const Mode mode : {Mode::Snapshot, Mode::Verify}) {
        INFO(Md::ModeName(mode));
        Front f(mode);
        f.ReadWords(Gpu(1), 2);
        for (std::uint64_t word = 0; word < 2; ++word) {
            f.Upload(Gpu(1, word * 4), 0x600 + static_cast<Word>(word));
        }
        StorageWrite(f, Gpu(1, 4), 0xd1d1); // after the upload: the drained word is the draw's
        f.model.calls = {};
        const auto words = f.ReadWords(Gpu(1), 2);
        CHECK(words[0] == 0x600);
        CHECK(words[1] == 0xd1d1);
        CHECK(Missed(f, Reason::GpuWrittenPage) == 1);
        CHECK(f.mech.totals.forwards == 0);
        CHECK(f.model.calls.drains == 1);
    }
}

TEST_CASE("Macro read md MD-B1: with the bits not fed every read the snapshots would answer drains, under its own reason",
          "[macro-read-md]") {
    Front f(Mode::Snapshot);
    f.model.gpu_written_fed = false;
    f.ReadWords(Gpu(1), 8); // no snapshot: that reason, not the new one
    CHECK(Missed(f, Reason::NoSnapshot) == 1);
    f.model.calls = {};
    f.model.written_at_drain.insert(f.model.DeviceAddress(Gpu(1))); // bits the back would not feed: they say nothing
    f.ReadWords(Gpu(1), 8); // would hit
    for (std::uint64_t word = 0; word < 8; ++word) {
        f.Upload(Gpu(1, word * 4), 1);
    }
    f.ReadWords(Gpu(1), 8); // would forward
    CHECK(Missed(f, Reason::GpuWrittenUnfed) == 2);
    CHECK(f.mech.totals.hits + f.mech.totals.forwards == 0);
    CHECK(f.model.calls.drains == 2);
    CHECK(f.model.calls.gpu_written == 0); // a bit that is not fed is never read
    f.mech.NoteHostWait();
    f.ReadWords(Gpu(1), 8); // refused by a snapshot rule: that reason
    CHECK(Missed(f, Reason::Unranged) == 1);
    CHECK(f.mech.totals.written_during_drain == 0); // not counted from bits that are not fed
    CHECK(f.model.calls.gpu_written == 0);
}

TEST_CASE("Macro read md MD-B1: a snapshot rule that refuses keeps its reason; the drains that saw a page's first GPU "
          "write are counted, always",
          "[macro-read-md]") {
    {   // A GPU-written page read after a host wait: the host wait's reason.
        Front f(Mode::Snapshot);
        f.ReadWords(Gpu(1), 8);
        StorageWrite(f, Gpu(1, 4), 5);
        f.mech.NoteHostWait();
        f.ReadWords(Gpu(1), 8);
        CHECK(Missed(f, Reason::Unranged) == 1);
        CHECK(Missed(f, Reason::GpuWrittenPage) == 0);
    }
    {   // A drain that runs the page's first GPU write: counted (statistics off).
        Front f(Mode::Snapshot);
        f.ReadWords(Gpu(1), 8);
        CHECK(f.mech.totals.written_during_drain == 0);
        f.model.written_at_drain.insert(f.model.DeviceAddress(Gpu(1)));
        f.mech.NoteHostWait();
        f.ReadWords(Gpu(1), 8);
        CHECK(f.mech.totals.written_during_drain == 1);
        // The page is GPU-written from here on: a later drain is not a first write.
        f.ReadWords(Gpu(1), 8);
        CHECK(Missed(f, Reason::GpuWrittenPage) == 1);
        CHECK(f.mech.totals.written_during_drain == 1);
        Md::Counters counters;
        Md::Publish(f.mech, counters);
        CHECK(Md::TakeCounters(counters).written_during_drain == 1);
    }
    {   // On the second page of a read; and not counted when nothing was written.
        Front f(Mode::Snapshot);
        f.ReadWords(Gpu(3, PageBytes - 8), 4);
        CHECK(f.mech.totals.written_during_drain == 0);
        f.model.written_at_drain.insert(f.model.DeviceAddress(Gpu(4)));
        f.mech.NoteHostWait();
        f.ReadWords(Gpu(3, PageBytes - 8), 4);
        CHECK(f.mech.totals.written_during_drain == 1);
    }
}

TEST_CASE("Macro read md MD-B1: the what-if counts a GPU-written page miss like the others, page class GPU-written",
          "[macro-read-md]") {
    Front f = Stats();
    StorageWrite(f, Gpu(1, 4), 0xd2d2);
    CHECK(MissBlocker(f) == Blocker::None); // the relaxed rules are about the snapshot drops, not this guard
    CHECK(Missed(f, Reason::GpuWrittenPage) == 1);
    CHECK(f.mech.totals.relaxed[Of(Blocker::None)][static_cast<std::size_t>(PageClass::GpuWritten)] ==
          std::array<std::uint64_t, 3>{0, 0, 1});
}

TEST_CASE("Macro read md MD-B1: over random sequences of storage writes by draws, every answer is the drained one",
          "[macro-read-md]") {
    std::uint64_t guarded = 0, hits = 0;
    for (std::uint64_t seed = 1; seed <= 150; ++seed) {
        std::mt19937_64 rng{seed};
        Front f(seed % 2 == 0 ? Mode::Verify : Mode::Snapshot, seed % 4 == 0 ? 16 : 1 << 10, seed % 4 == 0 ? 4 : 1 << 6);
        for (int step = 0; step < 300; ++step) {
            const auto page = rng() % PageCount;
            const auto address = Gpu(page, (rng() % 6) * 4);
            switch (rng() % 8) {
            case 0:
                f.Upload(address, static_cast<Word>(rng()));
                break;
            case 1:
                StorageWrite(f, address, static_cast<Word>(rng()));
                break;
            case 2:
                f.Draw();
                break;
            default: {
                const auto count = 1 + rng() % 6;
                const auto at = rng() % 4 == 0 ? Gpu(page % (PageCount - 1), PageBytes - 8) : address;
                const auto expected = f.model.Expected(at, count);
                REQUIRE(f.ReadWords(at, count) == expected);
                break;
            }
            }
        }
        CHECK(f.mech.totals.differences == 0);
        guarded += Missed(f, Reason::GpuWrittenPage);
        hits += f.mech.totals.hits + f.mech.totals.forwards;
    }
    INFO(guarded << " guarded, " << hits << " hits and forwards");
    CHECK(guarded > 1000);
    CHECK(hits > 1000);
}

// The FrontRunOnBack what-if (statistics only): the reads by the class of the running macro.
TEST_CASE("Macro read md by macro: the class is classified once per start and code generation", "[macro-read-md]") {
    using C = Md::MacroClass;
    using Verdict = Tegra::MacroEffects::Verdict;
    Md::Mechanism m(Mode::Snapshot, true);
    int calls = 0;
    const auto eligible = [&] {
        ++calls;
        return Verdict{C::Eligible, 0};
    };
    const auto refused = [&] {
        ++calls;
        return Verdict{C::NotBackWritable, 0x200};
    };
    CHECK(m.ClassOfMacro(0x40, 7, eligible) == C::Eligible);
    CHECK(m.ClassOfMacro(0x40, 7, refused) == C::Eligible); // cached: the classifier does not run again
    CHECK(m.ClassOfMacro(0x10, 7, refused) == C::NotBackWritable);
    CHECK(m.ClassOfMacro(0x10, 7, eligible) == C::NotBackWritable);
    CHECK(calls == 2);
    auto t = m.Take();
    CHECK(t.macro_starts[static_cast<std::size_t>(C::Eligible)] == 1);
    CHECK(t.macro_starts[static_cast<std::size_t>(C::NotBackWritable)] == 1);
    CHECK(t.refused_method == 0x200);
    CHECK(t.refused_method_macros == 1);
    // The gauges stay across windows.
    t = m.Take();
    CHECK(t.macro_starts[static_cast<std::size_t>(C::Eligible)] == 1);
    CHECK(t.refused_method_macros == 1);
    // A new code generation classifies again and starts the gauges over.
    CHECK(m.ClassOfMacro(0x40, 8, [&] { ++calls; return Verdict{C::DataRam, 0}; }) == C::DataRam);
    CHECK(calls == 3);
    t = m.Take();
    CHECK(t.macro_starts[static_cast<std::size_t>(C::Eligible)] == 0);
    CHECK(t.macro_starts[static_cast<std::size_t>(C::NotBackWritable)] == 0);
    CHECK(t.macro_starts[static_cast<std::size_t>(C::DataRam)] == 1);
    CHECK(t.refused_method_macros == 0);
}

TEST_CASE("Macro read md by macro: the most frequent first refused method counts macros, the lowest on a tie",
          "[macro-read-md]") {
    using C = Md::MacroClass;
    using Verdict = Tegra::MacroEffects::Verdict;
    Md::Mechanism m(Mode::Snapshot, true);
    (void)m.ClassOfMacro(0x10, 1, [] { return Verdict{C::NotBackWritable, 0x300}; });
    (void)m.ClassOfMacro(0x20, 1, [] { return Verdict{C::NotBackWritable, 0x2a0}; });
    auto t = m.Take();
    CHECK(t.refused_method == 0x2a0); // tie: the lowest
    CHECK(t.refused_method_macros == 1);
    (void)m.ClassOfMacro(0x30, 1, [] { return Verdict{C::NotBackWritable, 0x300}; });
    // A read of an already classified macro does not count it again.
    (void)m.ClassOfMacro(0x20, 1, [] { return Verdict{C::NotBackWritable, 0x2a0}; });
    (void)m.ClassOfMacro(0x40, 1, [] { return Verdict{C::Eligible, 0x2a0}; }); // another class: not counted
    t = m.Take();
    CHECK(t.refused_method == 0x300);
    CHECK(t.refused_method_macros == 2);
    CHECK(Md::FormatMacroMdByMacro(t, 1.0, 1.0).ends_with(
        "; first method that kept a macro on the front, most frequent: 0x300 (2 macros)"));
}

TEST_CASE("Macro read md by macro: reads, drained reads and wait by class; publish, take and the line", "[macro-read-md]") {
    using C = Md::MacroClass;
    using Verdict = Tegra::MacroEffects::Verdict;
    Md::Mechanism m(Mode::Snapshot, true);
    (void)m.ClassOfMacro(0x20, 1, [] { return Verdict{C::Eligible, 0}; });
    (void)m.ClassOfMacro(0x30, 1, [] { return Verdict{C::DataRam, 0}; });
    (void)m.ClassOfMacro(0x31, 1, [] { return Verdict{C::DataRam, 0}; });
    (void)m.ClassOfMacro(0x32, 1, [] { return Verdict{C::NotBackWritable, 0x1d0}; });
    m.NoteMacroRead(C::Eligible, true, 3'000);
    m.NoteMacroRead(C::Eligible, false, 0);
    m.NoteMacroRead(C::DataRam, true, 500);
    Md::Counters counters;
    Md::Publish(m, counters);
    const Md::Totals t = Md::TakeCounters(counters);
    const auto at = [](const auto& array, C c) { return array[static_cast<std::size_t>(c)]; };
    CHECK(at(t.macro_reads, C::Eligible) == 2);
    CHECK(at(t.macro_drained, C::Eligible) == 1);
    CHECK(at(t.macro_wait_ticks, C::Eligible) == 3'000);
    CHECK(at(t.macro_reads, C::DataRam) == 1);
    CHECK(at(t.macro_drained, C::DataRam) == 1);
    CHECK(at(t.macro_wait_ticks, C::DataRam) == 500);
    CHECK(at(t.macro_starts, C::DataRam) == 2);
    CHECK(at(t.macro_reads, C::NoFifoRead) == 0);
    CHECK(t.refused_method == 0x1d0);
    CHECK(t.refused_method_macros == 1);
    // The window is taken; the gauges are not.
    const Md::Totals again = Md::TakeCounters(counters);
    CHECK(at(again.macro_reads, C::Eligible) == 0);
    CHECK(at(again.macro_starts, C::DataRam) == 2);
    CHECK(again.refused_method == 0x1d0);
    CHECK(again.refused_method_macros == 1);
    // 2 s, 10 ticks per us: eligible 1 read/s, 0.5 drained/s (rounded), 150 us/s of wait.
    const std::string line = Md::FormatMacroMdByMacro(t, 10.0, 2.0);
    CHECK(line.rfind("Macro memory reads by macro (FrontRunOnBack what-if, statistics only): macros seen: eligible 1, "
                     "no FIFO read 0, uses 0x157 0, computed method 0, data RAM 2, reads a register 0, not back-writable 1; ",
                     0) == 0);
    CHECK(line.find("reads/s and drained/s (front wait us/s) by class: eligible 1/0 (150), no FIFO read 0/0 (0),") !=
          std::string::npos);
    CHECK(line.find(", data RAM 0/0 (25), reads a register 0/0 (0), not back-writable 0/0 (0); first method that kept a macro on the front, "
                    "most frequent: 0x1d0 (1 macros)") != std::string::npos);
    CHECK(line.find('\n') == std::string::npos);
}
