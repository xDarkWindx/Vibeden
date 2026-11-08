// SPDX-License-Identifier: GPL-3.0-or-later
#include <array>
#include <bit>
#include <limits>
#include "video_core/host1x/native_av1_decoder.h"
extern "C" {
#include <libavcodec/avcodec.h>
#include <libavutil/hwcontext.h>
#include <libavutil/opt.h>
}

namespace FFmpeg {
struct NativeAv1Decoder::Impl {
    AVCodecContext* context{};
    AVBufferRef* device{};
    AVPixelFormat hardware_format{AV_PIX_FMT_NONE};
    std::string description, error;
    bool open{};
    struct Stamp { u64 submission, timestamp; };

    ~Impl() { avcodec_free_context(&context); av_buffer_unref(&device); }
    bool Fail(std::string message, int code = 0) {
        char detail[AV_ERROR_MAX_STRING_SIZE]{};
        if (code) { av_strerror(code, detail, sizeof(detail)); message += ": "; message += detail; }
        error = std::move(message);
        return false;
    }
    static AVPixelFormat Format(AVCodecContext* ctx, const AVPixelFormat* choices) {
        const auto wanted = static_cast<Impl*>(ctx->opaque)->hardware_format;
        for (; *choices != AV_PIX_FMT_NONE; ++choices) if (*choices == wanted) return wanted;
        return AV_PIX_FMT_NONE; // A requested GPU decode must not silently become software.
    }
    bool Receive(std::vector<NativeAv1Frame>& frames) {
        for (;;) {
            AVFrame* frame = av_frame_alloc();
            if (!frame) return Fail("cannot allocate AV1 frame");
            const int ret = avcodec_receive_frame(context, frame);
            if (ret < 0) {
                av_frame_free(&frame);
                if (ret == AVERROR(EAGAIN) || ret == AVERROR_EOF) return true;
                return Fail("AV1 receive failed", ret);
            }
            AVFrame* host = frame;
            if (frame->hw_frames_ctx) {
                host = av_frame_alloc();
                if (!host) { av_frame_free(&frame); return Fail("cannot allocate AV1 download frame"); }
                const int transfer = av_hwframe_transfer_data(host, frame, 0);
                const int props = transfer < 0 ? transfer : av_frame_copy_props(host, frame);
                if (props < 0) {
                    av_frame_free(&host); av_frame_free(&frame);
                    return Fail("AV1 hardware download failed", props);
                }
            }
            NativeAv1Frame result;
            const bool copied = CopyNativeAv1Frame(*host, result);
            const bool stamped = host->opaque_ref && host->opaque_ref->size == sizeof(Stamp);
            if (stamped) {
                Stamp stamp;
                std::memcpy(&stamp, host->opaque_ref->data, sizeof(stamp));
                result.submission_id = stamp.submission;
                result.timestamp = stamp.timestamp;
            }
            if (host != frame) av_frame_free(&host);
            av_frame_free(&frame);
            if (!copied || !stamped) return Fail(!copied ? "unsupported AV1 output layout/depth/stride" :
                                                           "AV1 output lost submission metadata");
            frames.push_back(std::move(result));
        }
    }
};

NativeAv1Decoder::NativeAv1Decoder(bool hardware) : impl{std::make_unique<Impl>()} {
    const AVCodec* codec = nullptr;
    if (!hardware) {
        codec = avcodec_find_decoder_by_name("libdav1d");
    } else {
        // Select a decoder that actually advertises hardware, rather than asking dav1d for a GPU context.
        constexpr std::array preferred = {
            AV_HWDEVICE_TYPE_CUDA,
#if defined(_WIN32)
            AV_HWDEVICE_TYPE_D3D11VA, AV_HWDEVICE_TYPE_DXVA2,
#endif
            AV_HWDEVICE_TYPE_VAAPI, AV_HWDEVICE_TYPE_VULKAN,
        };
        for (auto type : preferred) {
            void* iterator = nullptr;
            while (!codec) {
                const AVCodec* candidate = av_codec_iterate(&iterator);
                if (!candidate) break;
                if (!av_codec_is_decoder(candidate) || candidate->id != AV_CODEC_ID_AV1) continue;
                for (int index = 0; const auto* config = avcodec_get_hw_config(candidate, index); ++index) {
                    if (config->device_type != type || !(config->methods & AV_CODEC_HW_CONFIG_METHOD_HW_DEVICE_CTX)) continue;
                    av_buffer_unref(&impl->device);
                    if (av_hwdevice_ctx_create(&impl->device, type, nullptr, nullptr, 0) >= 0) {
                        codec = candidate;
                        impl->hardware_format = config->pix_fmt;
                        break;
                    }
                }
            }
            if (codec) break;
        }
    }
    if (!codec) { impl->Fail(hardware ? "AV1 hardware decoder/device unavailable" : "FFmpeg has no libdav1d decoder"); return; }
    impl->context = avcodec_alloc_context3(codec);
    if (!impl->context) { impl->Fail("cannot allocate AV1 context"); return; }
    auto* ctx = impl->context;
    ctx->flags |= AV_CODEC_FLAG_COPY_OPAQUE | AV_CODEC_FLAG_LOW_DELAY;
    ctx->thread_type &= ~FF_THREAD_FRAME;
    if (!hardware && av_opt_set_int(ctx->priv_data, "max_frame_delay", 1, 0) < 0) {
        impl->Fail("libdav1d does not support bounded frame delay"); return;
    }
    if (hardware) {
        ctx->hw_device_ctx = av_buffer_ref(impl->device);
        if (!ctx->hw_device_ctx) { impl->Fail("cannot retain AV1 hardware device"); return; }
        ctx->opaque = impl.get();
        ctx->get_format = Impl::Format;
    }
    const int ret = avcodec_open2(ctx, codec, nullptr);
    if (ret < 0) { impl->Fail("cannot open AV1 decoder", ret); return; }
    impl->description = codec->name;
    if (hardware) {
        const auto type = reinterpret_cast<AVHWDeviceContext*>(impl->device->data)->type;
        impl->description += " hardware:" + std::string{av_hwdevice_get_type_name(type)};
    } else {
        impl->description += " software";
    }
    impl->open = true;
}
NativeAv1Decoder::~NativeAv1Decoder() = default;
bool NativeAv1Decoder::IsOpen() const { return impl->open; }
const std::string& NativeAv1Decoder::Description() const { return impl->description; }
const std::string& NativeAv1Decoder::Error() const { return impl->error; }
void NativeAv1Decoder::Reset() { if (impl->open) avcodec_flush_buffers(impl->context); }

bool NativeAv1Decoder::Decode(std::span<const u8> data, u64 submission, u64 timestamp, bool eos,
                              std::vector<NativeAv1Frame>& frames) {
    if (!impl->open) return impl->Fail("AV1 context is not open");
    AVPacket* packet = nullptr;
    if (!eos) {
        if (data.empty() || data.size() > size_t{std::numeric_limits<int>::max()}) return impl->Fail("invalid AV1 packet size");
        packet = av_packet_alloc();
        if (!packet) return impl->Fail("cannot allocate AV1 packet");
        if (av_new_packet(packet, static_cast<int>(data.size())) < 0) {
            av_packet_free(&packet); return impl->Fail("cannot allocate padded AV1 input");
        }
        std::memcpy(packet->data, data.data(), data.size());
        packet->pts = std::bit_cast<s64>(submission);
        packet->opaque_ref = av_buffer_alloc(sizeof(Impl::Stamp));
        if (!packet->opaque_ref) { av_packet_free(&packet); return impl->Fail("cannot allocate AV1 submission metadata"); }
        const Impl::Stamp stamp{submission, timestamp};
        std::memcpy(packet->opaque_ref->data, &stamp, sizeof(stamp));
    }
    int ret = avcodec_send_packet(impl->context, packet);
    if (ret == AVERROR(EAGAIN)) {
        if (!impl->Receive(frames)) { av_packet_free(&packet); return false; }
        ret = avcodec_send_packet(impl->context, packet);
    }
    av_packet_free(&packet);
    if (ret < 0 && !(eos && ret == AVERROR_EOF)) return impl->Fail("AV1 input rejected", ret);
    const bool received = impl->Receive(frames);
    if (eos && received) Reset();
    return received;
}
} // namespace FFmpeg
