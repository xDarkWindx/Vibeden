// SPDX-FileCopyrightText: Copyright 2026 Vibeden contributors
// SPDX-License-Identifier: GPL-3.0-or-later

// D1 (docs/ocarina-walk-design.md 9.2): whether one alias copy of a joined image writes every
// texel of the new image, by the definition of Eglantine-Community/Eglantine 7795aac2a
// (texture_cache.h, `alias_copy` and `writes_whole_image`). P-2a (same doc, 39 as amended by 41.2)
// decides the upload of the new image with it, on the copies AddImageAlias really made
// (DecideUpload). And, statistics only, the distinct sizes created at the address recreated most in
// a report interval.

#pragma once

#include <algorithm>
#include <cstdint>
#include <span>
#include <string>
#include <unordered_map>
#include <utility>
#include <vector>

#include "video_core/texture_cache/types.h"

namespace VideoCommon::AliasCover {

/// What the predicate reads of an image.
struct ImageFacts {
    bool type_2d;
    std::uint32_t format;
    std::uint32_t samples;
    /// Here the Sparse flag (non-contiguous guest memory). The reference excludes images with
    /// unwritten sparse tiles, a flag this cache does not have; Sparse includes them, so the count
    /// can only come out lower.
    bool sparse;
};

/// The alias an overlap of the join became, as the join's copy loop sees it.
struct Alias {
    ImageFacts image;
    bool gpu_modified;
    bool cpu_modified;
    bool safe_gpu_copy;
    bool has_copies; ///< The alias was added to the new image (it has an entry with copies)
};

/// Extent of one level of the new image, in blocks of its format.
struct LevelBlocks {
    std::uint32_t width;
    std::uint32_t height;
};

/// The join's copy loop copies this alias into the new image (the same conditions it tests).
[[nodiscard]] constexpr bool IsCopied(const Alias& alias, std::uint32_t target_samples) {
    return alias.has_copies && !alias.cpu_modified && alias.gpu_modified && alias.safe_gpu_copy &&
           alias.image.samples == target_samples;
}

/// That copy writes every texel of the new image: a plain copy (same format, both 2D, neither
/// sparse) that, for every level, has one region from the origin of the level, layer 0 on, every
/// layer, at least the level's extent in blocks.
[[nodiscard]] inline bool WritesWholeImage(const Alias& alias, const ImageFacts& target,
                                           std::span<const LevelBlocks> levels, std::int32_t layers,
                                           std::span<const ImageCopy> copies) {
    if (!IsCopied(alias, target.samples) || !target.type_2d || !alias.image.type_2d ||
        alias.image.format != target.format || alias.image.sparse || target.sparse || levels.empty()) {
        return false;
    }
    for (std::size_t level = 0; level < levels.size(); ++level) {
        const bool covered = std::ranges::any_of(copies, [&](const ImageCopy& copy) {
            return copy.dst_subresource.base_level == static_cast<std::int32_t>(level) &&
                   copy.dst_subresource.base_layer == 0 && copy.dst_subresource.num_layers >= layers &&
                   copy.dst_offset == Offset3D{} && copy.extent.width >= levels[level].width &&
                   copy.extent.height >= levels[level].height;
        });
        if (!covered) {
            return false;
        }
    }
    return true;
}

/// One alias copy of the join, as the copy loop will run it: the alias and the copies into the new
/// image that AddImageAlias made (the new image's AliasedImage entry; empty when it has none).
struct AliasCopy {
    Alias alias;
    std::span<const ImageCopy> copies;
};

/// P-2a: some alias copy the join runs writes every texel of the new image.
[[nodiscard]] inline bool AnyWritesWholeImage(std::span<const AliasCopy> aliases, const ImageFacts& target,
                                              std::span<const LevelBlocks> levels, std::int32_t layers) {
    return std::ranges::any_of(aliases, [&](const AliasCopy& candidate) {
        return WritesWholeImage(candidate.alias, target, levels, layers, candidate.copies);
    });
}

/// How the new image of a join gets its first contents.
enum class Upload {
    Guest,                 ///< RefreshContents: the guest bytes are uploaded
    SkippedCoveringClear,  ///< A clear that covers it comes next (gpu-contract-inventory.md 7.10.11)
    SkippedWholeAliasCopy, ///< An alias copy of the join writes it whole before anything reads it (P-2a)
};

/// Policy alias_copy_upload (docs/native-shader-gaps.md S16.37): whether P-2a may skip the upload (Skip, the
/// default) or the image is always uploaded as before P-2a (Upload, for bisection).
enum class AliasCopyUpload : std::uint8_t { Skip, Upload };

/// P-2a: the covering clear decides first, as before. Otherwise the upload is skipped when an alias
/// copy writes the whole image, unless the upload is deferred: an asynchronous decode lands after the
/// join's copies and overwrites them, so skipping it would change the contents. With the policy at
/// Upload the alias copy never skips it.
[[nodiscard]] constexpr Upload DecideUpload(bool covering_clear, bool whole_alias_copy, bool deferred_upload,
                                            AliasCopyUpload policy) {
    if (covering_clear) {
        return Upload::SkippedCoveringClear;
    }
    if (policy == AliasCopyUpload::Skip && whole_alias_copy && !deferred_upload) {
        return Upload::SkippedWholeAliasCopy;
    }
    return Upload::Guest;
}

/// The sizes created at each address in one report interval, and the address created most.
class RecreatedSizes {
public:
    static constexpr std::size_t MaxSizesPerAddress = 64; ///< Distinct sizes kept per address

    struct Top {
        std::uint64_t address = 0;
        std::uint64_t created = 0;  ///< Images created at it in the interval
        /// Distinct width x height among the sizes kept; with `saturated`, a lower bound.
        std::uint64_t distinct = 0;
        std::uint32_t min_side = 0; ///< Smallest side over every creation (kept or not)
        std::uint32_t max_side = 0; ///< Largest side over every creation
        /// Kept sizes whose width differs from the height; with `saturated`, a lower bound.
        std::uint64_t non_square = 0;
        /// A distinct size came after MaxSizesPerAddress were kept and was not stored (Walk-B3):
        /// `distinct` and `non_square` are then only "at least".
        bool saturated = false;
    };

    /// Notes a creation; a new interval starts over. Returns the top of the interval.
    Top Note(std::uint64_t interval, std::uint64_t address, std::uint32_t width, std::uint32_t height) {
        if (interval != current_interval) {
            entries.clear();
            top = {};
            current_interval = interval;
        }
        Entry& entry = entries[address];
        ++entry.created;
        // The sides are kept over every creation, outside the bounded list of sizes.
        entry.min_side = (std::min)({entry.min_side, width, height});
        entry.max_side = (std::max)({entry.max_side, width, height});
        const std::pair<std::uint32_t, std::uint32_t> size{width, height};
        if (std::ranges::find(entry.sizes, size) == entry.sizes.end()) {
            if (entry.sizes.size() < MaxSizesPerAddress) {
                entry.sizes.push_back(size);
            } else {
                entry.saturated = true;
            }
        }
        // The top address itself always passes: its count just grew past the top's.
        if (entry.created > top.created) {
            top = Summarize(address, entry);
        }
        return top;
    }

private:
    struct Entry {
        std::uint64_t created = 0;
        std::vector<std::pair<std::uint32_t, std::uint32_t>> sizes;
        std::uint32_t min_side = UINT32_MAX;
        std::uint32_t max_side = 0;
        bool saturated = false;
    };

    static Top Summarize(std::uint64_t address, const Entry& entry) {
        Top result{.address = address,
                   .created = entry.created,
                   .distinct = entry.sizes.size(),
                   .min_side = entry.min_side,
                   .max_side = entry.max_side,
                   .saturated = entry.saturated};
        for (const auto& [width, height] : entry.sizes) {
            result.non_square += width != height ? 1 : 0;
        }
        return result;
    }

    std::uint64_t current_interval = ~std::uint64_t{0};
    std::unordered_map<std::uint64_t, Entry> entries;
    Top top{};
};

/// The sizes part of the report line for the top address. After a saturation the counts are said
/// as lower bounds, never as totals (Walk-B3); the sides cover every creation either way.
[[nodiscard]] inline std::string DescribeSizes(const RecreatedSizes::Top& top) {
    const std::string bound = top.saturated ? "at least " : "";
    return std::to_string(top.created) + " creations, " + bound + std::to_string(top.distinct) +
           " distinct sizes, sides " + std::to_string(top.min_side) + " to " + std::to_string(top.max_side) + ", " +
           bound + std::to_string(top.non_square) + " not square" +
           (top.saturated ? " (more than " + std::to_string(RecreatedSizes::MaxSizesPerAddress) +
                                " distinct sizes: the list stopped keeping them)"
                          : std::string{});
}

} // namespace VideoCommon::AliasCover
