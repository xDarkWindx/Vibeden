// SPDX-FileCopyrightText: Copyright 2026 Vibeden contributors
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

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
};

/// What to bind for that record.
enum class BufferTextureView : u8 {
    Use,               ///< The record's view
    NullEmpty,         ///< The null view; the record names none (not a refusal)
    NullInteger,       ///< The null view; an integer format cannot serve a float sample
    NullNoHandle,      ///< The null view; the view has no handle of the descriptor's type
    NullNotDepth,      ///< The null view; a depth descriptor and a view whose aspect is not exactly depth
    NullNoDepthCompare ///< The null view; a depth view whose format cannot be sampled with comparison
};

/// The selection of the view of a buffer-backed table record. The table binds every record, including records this
/// instruction cannot sample (FE light lists: a point-light cube slot can hold a single-layer 2D); such a record binds a
/// typed null view instead of a view the descriptor cannot use. A depth descriptor needs exactly a depth aspect (a
/// stencil-only view of a combined format and a color view do not qualify) whose format supports comparison sampling.
/// A color descriptor keeps what it accepted before S13b: any aspect, the depth one included.
constexpr BufferTextureView SelectBufferTextureView(const BufferTextureViewInput& in) {
    if (in.empty_slot) return BufferTextureView::NullEmpty;
    if (in.integer_format) return BufferTextureView::NullInteger;
    if (!in.has_handle) return BufferTextureView::NullNoHandle;
    if (in.descriptor_depth) {
        if (in.aspect != ViewAspect::Depth) return BufferTextureView::NullNotDepth;
        if (!in.supports_depth_compare) return BufferTextureView::NullNoDepthCompare;
    }
    return BufferTextureView::Use;
}

constexpr const char* BufferTextureViewName(BufferTextureView view) {
    switch (view) {
    case BufferTextureView::Use: return "use";
    case BufferTextureView::NullEmpty: return "empty record";
    case BufferTextureView::NullInteger: return "integer format";
    case BufferTextureView::NullNoHandle: return "no view of the type";
    case BufferTextureView::NullNotDepth: return "aspect is not depth";
    case BufferTextureView::NullNoDepthCompare: return "no depth comparison";
    }
    return "unknown";
}

} // namespace VideoCommon
