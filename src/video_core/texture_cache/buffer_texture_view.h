// SPDX-FileCopyrightText: Copyright 2026 Vibeden contributors
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#include <algorithm>
#include <vector>

#include "common/common_types.h"

namespace VideoCommon {

/// The aspect an image view was created with, as the backend reports it (Vulkan: ImageView::ViewAspectMask).
enum class ViewAspect : u8 {
    None,         ///< No image aspect: a buffer view or the null view
    Color,
    Depth,
    Stencil,      ///< Stencil only, such as the stencil view of a combined depth-stencil format
    DepthStencil, ///< Both aspects (render target views)
};

/// One record of a buffer-backed texture table at bind time (docs/native-shader-gaps.md S13.11 item 3, S13.15).
struct BufferTextureViewInput {
    bool descriptor_depth;       ///< The descriptor samples with depth comparison
    bool empty_slot;             ///< The record names no view (the null view id)
    bool has_handle;             ///< The view has a handle of the descriptor's texture type
    bool integer_format;         ///< The view's format is an integer one
    ViewAspect aspect;           ///< The aspect the view was created with
    bool supports_depth_compare; ///< The view's format supports depth comparison sampling
    /// Policy buffer_table_depth_on_color=bind (S13.47): a colour view in a depth descriptor is bound as it is
    bool bind_color_under_depth{};
    /// Policy buffer_table_depth_compare=null (S16.37): a depth descriptor binds the null view for every record
    bool null_depth_compare{};
};

/// What to bind for that record.
enum class BufferTextureView : u8 {
    Use,               ///< The record's view
    NullEmpty,         ///< The null view; the record names none (not a refusal)
    NullInteger,       ///< The null view; an integer format cannot serve a float sample
    NullNoHandle,      ///< The null view; the view has no handle of the descriptor's type
    NullNotDepth,      ///< The null view; a depth descriptor and a view whose aspect is not exactly depth
    NullNoDepthCompare, ///< The null view; a depth view whose format cannot be sampled with comparison
    /// The record's colour view in a depth descriptor, bound as it is (policy buffer_table_depth_on_color=bind, S13.47):
    /// sampling with comparison a format without that support is undefined by Vulkan; a declared mitigation
    UseColorUnderDepth,
    /// The null view; a depth descriptor whose record would have been bound, with the policy
    /// buffer_table_depth_compare=null (docs/native-shader-gaps.md S16.37, bisection): what the reference ends up
    /// binding for the shadow table of CB0+0x520 (S16.32)
    NullDepthComparePolicy,
};

/// The selection of the view of a buffer-backed table record. The table binds every record, including records this
/// instruction cannot sample (FE light lists: a point-light cube slot can hold a single-layer 2D); such a record binds a
/// typed null view instead of a view the descriptor cannot use. A depth descriptor needs exactly a depth aspect (a
/// stencil-only view of a combined format and a color view do not qualify) whose format supports comparison sampling.
/// A color descriptor keeps what it accepted before S13b: any aspect, the depth one included.
constexpr BufferTextureView SelectBufferTextureViewOfRecord(const BufferTextureViewInput& in) {
    if (in.empty_slot) return BufferTextureView::NullEmpty;
    if (in.integer_format) return BufferTextureView::NullInteger;
    if (!in.has_handle) return BufferTextureView::NullNoHandle;
    if (in.descriptor_depth) {
        if (in.aspect != ViewAspect::Depth) {
            // Only a colour view, and only with the policy: stencil-only, combined and aspect-less views stay null.
            if (in.aspect == ViewAspect::Color && in.bind_color_under_depth) return BufferTextureView::UseColorUnderDepth;
            return BufferTextureView::NullNotDepth;
        }
        if (!in.supports_depth_compare) return BufferTextureView::NullNoDepthCompare;
    }
    return BufferTextureView::Use;
}

/// The selection, then the policy buffer_table_depth_compare (S16.37): with null, a depth descriptor binds the null
/// view where the record would have been bound. Only then: a record that is null for its own reason keeps it, so the
/// policy's counter says how many bindings it took away.
constexpr BufferTextureView SelectBufferTextureView(const BufferTextureViewInput& in) {
    const BufferTextureView chosen = SelectBufferTextureViewOfRecord(in);
    if (in.descriptor_depth && in.null_depth_compare &&
        (chosen == BufferTextureView::Use || chosen == BufferTextureView::UseColorUnderDepth)) {
        return BufferTextureView::NullDepthComparePolicy;
    }
    return chosen;
}

constexpr const char* BufferTextureViewName(BufferTextureView view) {
    switch (view) {
    case BufferTextureView::Use: return "use";
    case BufferTextureView::NullEmpty: return "empty record";
    case BufferTextureView::NullInteger: return "integer format";
    case BufferTextureView::NullNoHandle: return "no view of the type";
    case BufferTextureView::NullNotDepth: return "aspect is not depth";
    case BufferTextureView::NullNoDepthCompare: return "no depth comparison";
    case BufferTextureView::UseColorUnderDepth: return "bound colour under depth compare";
    case BufferTextureView::NullDepthComparePolicy: return "depth compare off by policy";
    }
    return "unknown";
}

/// The warnings of buffer-backed records that bind a null view (docs/native-shader-gaps.md S13.47): one line per distinct
/// combination of (choice, format, descriptor type, depth), up to LIMIT combinations, then one line saying the limit was
/// reached and nothing more. A combination already said is not said again. The caller owns one per thread that binds.
struct BufferTextureViewWarnings {
    static constexpr size_t LIMIT = 32;
    struct Combination {
        BufferTextureView choice{};
        u32 format{};
        u32 type{};
        bool depth{};
        bool operator==(const Combination&) const = default;
    };
    enum class Action : u8 {
        Log,      ///< A new combination: say it
        Repeat,   ///< Said before
        LogLimit, ///< The first new combination past the limit: say that the limit was reached
        Silent,   ///< Past the limit, already said
    };

    [[nodiscard]] Action Take(const Combination& combination) {
        if (std::find(seen.begin(), seen.end(), combination) != seen.end()) {
            return Action::Repeat;
        }
        if (seen.size() < LIMIT) {
            seen.push_back(combination);
            return Action::Log;
        }
        if (!limit_said) {
            limit_said = true;
            return Action::LogLimit;
        }
        return Action::Silent;
    }

    std::vector<Combination> seen;
    bool limit_said{};
};

} // namespace VideoCommon
