// SPDX-FileCopyrightText: Copyright 2026 Vibeden contributors
// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <optional>
#include "common/common_types.h"
#include "video_core/buffer_cache/storage_buffer_size.h"

namespace VideoCommon {

/// Inventory 7.9.42 (M17 phase 1): a storage descriptor whose buffer pointer is not in the constant buffer but in the
/// memory a constant buffer pointer (the "holder") points to, `indirect_offset` bytes past it: a table of pointers.
/// The same value as the default of Shader::StorageBufferDescriptor::indirect_offset, a pointer read straight from
/// the constant buffer (this header does not depend on the shader recompiler).
inline constexpr u32 NO_TABLE_ENTRY = ~0U;

/// What the binding of a table entry found. The holder is the word the constant buffer holds; the entry is read from
/// guest memory at holder + indirect offset and is the buffer pointer, bound as a native pointer from there on.
struct TableEntry {
    GPUVAddr entry_addr{};                  ///< holder + indirect offset; 0 when the holder is null
    std::optional<DAddr> entry_device_addr; ///< where the entry is in device memory (unset unless it is mapped)
    GPUVAddr pointer{};                     ///< the buffer pointer read from the entry; 0 with a null reason
    std::optional<NativeStorageNull> null_reason;
};

/// Inventory 7.9.59: a word a storage binding reads from a constant buffer (the slot's pointer or holder, or the NVN size
/// word after it). The slots of M17 phase 2 are declared by the program's structure, not by whether they exist in this
/// draw, so the word can be unmapped: that is a reason of its own, never a zero word (a zero holder is
/// TableHolderNull, a zero pointer an unbound slot).
struct SlotWord {
    u64 value{}; ///< the word; 0 with a null reason
    std::optional<NativeStorageNull> null_reason;
};

/// Inventory 7.9.59: `word` is what MemoryManager::TryRead returned (empty when the address is not mapped).
[[nodiscard]] constexpr SlotWord ResolveSlotWord(const std::optional<u64>& word) {
    if (!word) {
        return SlotWord{.value = 0, .null_reason = NativeStorageNull::SlotUnmapped};
    }
    return SlotWord{.value = *word, .null_reason = std::nullopt};
}

/// Inventory 7.9.42: resolves one table entry. `translate(GPUVAddr) -> std::optional<DAddr>` is the GPU page table and
/// `read(GPUVAddr) -> u64` reads a guest word; the entry is read only when it is mapped, because a read of an unmapped
/// address asserts (MemoryManager::Read) and reads 0, which would be counted as a null entry. Every way to a null
/// binding has its reason: the holder is null, the entry address is past the end of the address space or not mapped,
/// or the entry is null. A pointer that is not mapped is the native path's own reason (NativeStorageNull::Unmapped).
template <class Translate, class Read>
[[nodiscard]] TableEntry ResolveTableEntry(u64 holder, u32 indirect_offset, Translate&& translate, Read&& read) {
    TableEntry entry;
    if (holder == 0) {
        entry.null_reason = NativeStorageNull::TableHolderNull;
        return entry;
    }
    entry.entry_addr = holder + indirect_offset;
    if (entry.entry_addr < holder) {
        entry.null_reason = NativeStorageNull::TableEntryUnmapped;
        return entry;
    }
    entry.entry_device_addr = translate(entry.entry_addr);
    if (!entry.entry_device_addr) {
        entry.null_reason = NativeStorageNull::TableEntryUnmapped;
        return entry;
    }
    entry.pointer = read(entry.entry_addr);
    if (entry.pointer == 0) {
        entry.null_reason = NativeStorageNull::TableEntryNull;
    }
    return entry;
}

} // namespace VideoCommon
