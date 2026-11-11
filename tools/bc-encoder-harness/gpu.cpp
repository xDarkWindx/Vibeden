// SPDX-FileCopyrightText: Copyright 2026 Vibeden contributors
// SPDX-License-Identifier: GPL-3.0-or-later

// Runs the production bc_encoder.comp (and, for one case, the production astc_decoder.comp in front
// of it) on Vulkan and checks every encoded block against the oracle of inventory 7.11.7, with
// property 5 replaced by 7.11.9. The oracle reads the block's fields (endpoints and indices) and
// compares them to ideal values computed here in double; decoded bytes are used only for the alpha
// of BC1 (property 2) and for the representable constant (property 4).

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <cstdlib>
#include <cstring>
#include <fstream>
#include <iostream>
#include <random>
#include <set>
#include <sstream>
#include <stdexcept>
#include <string>
#include <utility>
#include <vector>
#include <vulkan/vulkan.h>
#include <catch2/catch_test_macros.hpp>
#include "video_core/texture_cache/bc_transcode.h"

namespace BcT = VideoCommon::BcTranscode;

namespace {

using u8 = std::uint8_t;
using u16 = std::uint16_t;
using u32 = std::uint32_t;
using u64 = std::uint64_t;

// ---------------------------------------------------------------------------------------------
// Images and blocks

struct Rgba {
    int r, g, b, a;
    bool operator==(const Rgba&) const = default;
};

struct Image {
    u32 width;
    u32 height;
    u32 layers;
    std::vector<u8> pixels; // RGBA8, row-major, layer after layer

    Image(u32 w, u32 h, u32 l) : width{w}, height{h}, layers{l}, pixels(size_t{w} * h * l * 4, 255) {}

    u8* At(u32 x, u32 y, u32 layer) {
        return pixels.data() + ((size_t{layer} * height + y) * width + x) * 4;
    }
    Rgba Get(u32 x, u32 y, u32 layer) const {
        const u8* p = pixels.data() + ((size_t{layer} * height + y) * width + x) * 4;
        return {p[0], p[1], p[2], p[3]};
    }
    void Set(u32 x, u32 y, u32 layer, Rgba c) {
        u8* p = At(x, y, layer);
        p[0] = static_cast<u8>(c.r);
        p[1] = static_cast<u8>(c.g);
        p[2] = static_cast<u8>(c.b);
        p[3] = static_cast<u8>(c.a);
    }
};

struct ColorFields {
    u16 c0, c1;
    std::array<u8, 16> index;
};

struct AlphaFields {
    u8 a0, a1;
    std::array<u8, 16> index;
};

ColorFields ReadColor(const u8* block) {
    ColorFields f{};
    f.c0 = static_cast<u16>(block[0] | (block[1] << 8));
    f.c1 = static_cast<u16>(block[2] | (block[3] << 8));
    u32 bits;
    std::memcpy(&bits, block + 4, 4);
    for (int i = 0; i < 16; ++i) f.index[i] = static_cast<u8>((bits >> (2 * i)) & 3);
    return f;
}

AlphaFields ReadAlpha(const u8* block) {
    AlphaFields f{};
    f.a0 = block[0];
    f.a1 = block[1];
    u64 bits = 0;
    for (int i = 0; i < 6; ++i) bits |= u64{block[2 + i]} << (8 * i);
    for (int i = 0; i < 16; ++i) f.index[i] = static_cast<u8>((bits >> (3 * i)) & 7);
    return f;
}

std::array<int, 3> Expand565(u16 c) {
    const int r = (c >> 11) & 31, g = (c >> 5) & 63, b = c & 31;
    return {(r << 3) | (r >> 2), (g << 2) | (g >> 4), (b << 3) | (b >> 2)};
}

// The colour palette in real arithmetic (channels in [0, 1]) and how many entries are opaque.
struct IdealPalette {
    std::array<std::array<double, 3>, 4> entry;
    int opaque;
};

bool FourColor(const ColorFields& f, bool bc3) {
    return bc3 || f.c0 > f.c1;
}

IdealPalette IdealColors(const ColorFields& f, bool bc3) {
    IdealPalette p{};
    const auto e0 = Expand565(f.c0), e1 = Expand565(f.c1);
    for (int c = 0; c < 3; ++c) {
        const double p0 = e0[c] / 255.0, p1 = e1[c] / 255.0;
        p.entry[0][c] = p0;
        p.entry[1][c] = p1;
        if (FourColor(f, bc3)) {
            p.entry[2][c] = (2 * p0 + p1) / 3;
            p.entry[3][c] = (p0 + 2 * p1) / 3;
        } else {
            p.entry[2][c] = (p0 + p1) / 2;
            p.entry[3][c] = 0;
        }
    }
    p.opaque = FourColor(f, bc3) ? 4 : 3;
    return p;
}

// Reference byte decoder (BC1/BC3 specification). Interpolated entries round to nearest; the
// oracle never compares interpolated bytes, only alpha 0/255 of BC1 and the constant of property 4.
std::array<Rgba, 16> DecodeBlock(const u8* block, bool bc3) {
    std::array<Rgba, 16> out{};
    const u8* color = bc3 ? block + 8 : block;
    const ColorFields f = ReadColor(color);
    const auto e0 = Expand565(f.c0), e1 = Expand565(f.c1);
    std::array<Rgba, 4> pal{};
    pal[0] = {e0[0], e0[1], e0[2], 255};
    pal[1] = {e1[0], e1[1], e1[2], 255};
    if (FourColor(f, bc3)) {
        pal[2] = {(2 * e0[0] + e1[0] + 1) / 3, (2 * e0[1] + e1[1] + 1) / 3, (2 * e0[2] + e1[2] + 1) / 3, 255};
        pal[3] = {(e0[0] + 2 * e1[0] + 1) / 3, (e0[1] + 2 * e1[1] + 1) / 3, (e0[2] + 2 * e1[2] + 1) / 3, 255};
    } else {
        pal[2] = {(e0[0] + e1[0]) / 2, (e0[1] + e1[1]) / 2, (e0[2] + e1[2]) / 2, 255};
        pal[3] = {0, 0, 0, 0};
    }
    for (int i = 0; i < 16; ++i) out[i] = pal[f.index[i]];
    if (bc3) {
        const AlphaFields a = ReadAlpha(block);
        std::array<int, 8> ap{};
        ap[0] = a.a0;
        ap[1] = a.a1;
        if (a.a0 > a.a1) {
            for (int i = 2; i < 8; ++i) ap[i] = ((8 - i) * a.a0 + (i - 1) * a.a1 + 3) / 7;
        } else {
            for (int i = 2; i < 6; ++i) ap[i] = ((6 - i) * a.a0 + (i - 1) * a.a1 + 2) / 5;
            ap[6] = 0;
            ap[7] = 255;
        }
        for (int i = 0; i < 16; ++i) out[i].a = ap[a.index[i]];
    }
    return out;
}

// Ideal alpha palette of 7.11.9, property 5, in real arithmetic.
std::array<double, 8> IdealAlpha(const AlphaFields& a) {
    std::array<double, 8> p{};
    p[0] = a.a0;
    p[1] = a.a1;
    if (a.a0 > a.a1) {
        for (int i = 2; i < 8; ++i) p[i] = ((8.0 - i) * a.a0 + (i - 1.0) * a.a1) / 7.0;
    } else {
        for (int i = 2; i < 6; ++i) p[i] = ((6.0 - i) * a.a0 + (i - 1.0) * a.a1) / 5.0;
        p[6] = 0;
        p[7] = 255;
    }
    return p;
}

// ---------------------------------------------------------------------------------------------
// Oracle

constexpr double ColorSlack = 1e-5;      // property 1: ties and the shader's float
constexpr double AlphaSlack = 1e-6;      // property 5: ties
constexpr double CovarianceZone = 1e-6;  // property 3: either orientation below this |covariance|
constexpr double HalfStepZone = 1e-4;    // property 3: either neighbour this close to a half step

using Pair = std::pair<u16, u16>; // {min, max}

Pair Unordered(u16 a, u16 b) {
    return {std::min(a, b), std::max(a, b)};
}

std::vector<int> QuantizeChoices(double value, int levels) {
    const double v = std::clamp(value, 0.0, 1.0) * levels;
    const double frac = v - std::floor(v);
    if (std::abs(frac - 0.5) < HalfStepZone) {
        return {static_cast<int>(std::floor(v)), static_cast<int>(std::floor(v)) + 1};
    }
    return {static_cast<int>(std::lround(v))};
}

// Every {c0, c1} the endpoint model of 7.11.7 property 3 accepts for the texel set T.
std::set<Pair> ModelPairs(const std::vector<std::array<int, 3>>& t) {
    std::array<int, 3> lo{255, 255, 255}, hi{0, 0, 0};
    for (const auto& x : t) {
        for (int c = 0; c < 3; ++c) {
            lo[c] = std::min(lo[c], x[c]);
            hi[c] = std::max(hi[c], x[c]);
        }
    }
    const int max_amp = std::max({hi[0] - lo[0], hi[1] - lo[1], hi[2] - lo[2]});
    std::set<Pair> pairs;
    for (int major = 0; major < 3; ++major) {
        if (hi[major] - lo[major] != max_amp) continue; // equal integer amplitudes: any of them
        // Orientation choices per channel: {false}, {true} or both inside the covariance zone.
        std::array<std::vector<bool>, 3> flips;
        for (int c = 0; c < 3; ++c) {
            long long cov = 0;
            for (const auto& x : t) {
                cov += static_cast<long long>(2 * x[c] - lo[c] - hi[c]) * (2 * x[major] - lo[major] - hi[major]);
            }
            const double normalized = static_cast<double>(cov) / (4.0 * 255.0 * 255.0);
            if (std::abs(normalized) < CovarianceZone) flips[c] = {false, true};
            else flips[c] = {normalized < 0};
        }
        for (const bool f0 : flips[0]) for (const bool f1 : flips[1]) for (const bool f2 : flips[2]) {
            const std::array<bool, 3> flip{f0, f1, f2};
            std::array<std::vector<int>, 3> q0, q1;
            for (int c = 0; c < 3; ++c) {
                double e0 = (flip[c] ? lo[c] : hi[c]) / 255.0;
                double e1 = (flip[c] ? hi[c] : lo[c]) / 255.0;
                const double inset = (e0 - e1) / 16.0;
                e0 -= inset;
                e1 += inset;
                const int levels = c == 1 ? 63 : 31;
                q0[c] = QuantizeChoices(e0, levels);
                q1[c] = QuantizeChoices(e1, levels);
            }
            auto pack = [](int r, int g, int b) { return static_cast<u16>((r << 11) | (g << 5) | b); };
            for (int r0 : q0[0]) for (int g0 : q0[1]) for (int b0 : q0[2])
                for (int r1 : q1[0]) for (int g1 : q1[1]) for (int b1 : q1[2])
                    pairs.insert(Unordered(pack(r0, g0, b0), pack(r1, g1, b1)));
        }
    }
    return pairs;
}

double Distance2(const std::array<double, 3>& a, const Rgba& t) {
    const double dr = a[0] - t.r / 255.0, dg = a[1] - t.g / 255.0, db = a[2] - t.b / 255.0;
    return dr * dr + dg * dg + db * db;
}

bool Representable(const std::array<int, 3>& rgb) {
    const auto expand = [](int v, int bits) {
        const int q = v >> (8 - bits);
        return bits == 5 ? (q << 3) | (q >> 2) : (q << 2) | (q >> 4);
    };
    return expand(rgb[0], 5) == rgb[0] && expand(rgb[1], 6) == rgb[1] && expand(rgb[2], 5) == rgb[2];
}

struct Failures {
    std::vector<std::string> list;
    size_t blocks = 0;
    void Add(const std::string& property, u32 layer, u32 bx, u32 by, const std::string& detail) {
        std::ostringstream s;
        s << property << " layer " << layer << " block (" << bx << ',' << by << "): " << detail;
        list.push_back(s.str());
    }
};

// Checks one encoded block against properties 1 to 6.
void CheckBlock(const Image& img, u32 layer, u32 bx, u32 by, const u8* block, bool bc3, Failures& fail) {
    ++fail.blocks;
    // The 16 texels after repeating the last row and column (the shader's main), and which of them
    // lie inside the image (property 6).
    std::array<Rgba, 16> texel{};
    std::array<bool, 16> inside{};
    for (u32 y = 0; y < 4; ++y) {
        for (u32 x = 0; x < 4; ++x) {
            const u32 px = bx * 4 + x, py = by * 4 + y;
            inside[y * 4 + x] = px < img.width && py < img.height;
            texel[y * 4 + x] = img.Get(std::min(px, img.width - 1), std::min(py, img.height - 1), layer);
        }
    }
    const auto in_t = [&](int i) { return bc3 || texel[i].a >= 128; };
    std::vector<std::array<int, 3>> t;
    for (int i = 0; i < 16; ++i) if (in_t(i)) t.push_back({texel[i].r, texel[i].g, texel[i].b});

    const ColorFields color = ReadColor(bc3 ? block + 8 : block);
    const auto decoded = DecodeBlock(block, bc3);

    // Property 2: alpha of BC1.
    if (!bc3) {
        for (int i = 0; i < 16; ++i) {
            if (!inside[i]) continue;
            const int want = texel[i].a <= 127 ? 0 : 255;
            if (decoded[i].a != want) {
                fail.Add("P2", layer, bx, by, "texel " + std::to_string(i) + " alpha in " +
                         std::to_string(texel[i].a) + " decodes " + std::to_string(decoded[i].a));
            }
        }
    }
    if (t.empty()) return; // BC1 block all transparent: property 2 only

    // Property 1: optimal colour index.
    const IdealPalette pal = IdealColors(color, bc3);
    for (int i = 0; i < 16; ++i) {
        if (!inside[i] || !in_t(i)) continue;
        const int idx = color.index[i];
        double best = 1e9;
        for (int p = 0; p < pal.opaque; ++p) best = std::min(best, Distance2(pal.entry[p], texel[i]));
        if (idx >= pal.opaque) {
            fail.Add("P1", layer, bx, by, "texel " + std::to_string(i) + " opaque but index " + std::to_string(idx));
            continue;
        }
        const double d = Distance2(pal.entry[idx], texel[i]);
        if (d > best + ColorSlack) {
            fail.Add("P1", layer, bx, by, "texel " + std::to_string(i) + " index " + std::to_string(idx) +
                     " distance " + std::to_string(d) + " > best " + std::to_string(best));
        }
    }

    // Property 3: endpoints from the model.
    const auto pairs = ModelPairs(t);
    if (!pairs.contains(Unordered(color.c0, color.c1))) {
        std::ostringstream s;
        s << "endpoints {" << std::hex << color.c0 << ',' << color.c1 << "} not among " << std::dec
          << pairs.size() << " model pairs, e.g. {" << std::hex << pairs.begin()->first << ','
          << pairs.begin()->second << '}';
        fail.Add("P3", layer, bx, by, s.str());
    }

    // Property 4: a representable constant comes back equal.
    bool constant = true;
    for (const auto& x : t) constant = constant && x == t.front();
    if (constant && Representable(t.front())) {
        for (int i = 0; i < 16; ++i) {
            if (!inside[i] || !in_t(i)) continue;
            const Rgba& d = decoded[i];
            if (d.r != t.front()[0] || d.g != t.front()[1] || d.b != t.front()[2]) {
                fail.Add("P4", layer, bx, by, "texel " + std::to_string(i) + " constant does not return");
            }
        }
    }

    // Property 5: alpha of BC3.
    if (bc3) {
        const AlphaFields a = ReadAlpha(block);
        int amin = 255, amax = 0;
        for (int i = 0; i < 16; ++i) {
            if (!inside[i]) continue;
            amin = std::min(amin, texel[i].a);
            amax = std::max(amax, texel[i].a);
        }
        if (a.a0 != amax || a.a1 != amin) {
            fail.Add("P5", layer, bx, by, "alpha endpoints " + std::to_string(a.a0) + ',' + std::to_string(a.a1) +
                     " != max,min " + std::to_string(amax) + ',' + std::to_string(amin));
        }
        const auto ap = IdealAlpha(a);
        for (int i = 0; i < 16; ++i) {
            if (!inside[i]) continue;
            double best = 1e9;
            for (const double v : ap) best = std::min(best, std::abs(v - texel[i].a));
            const double d = std::abs(ap[a.index[i]] - texel[i].a);
            if (d > best + AlphaSlack) {
                fail.Add("P5", layer, bx, by, "texel " + std::to_string(i) + " alpha " + std::to_string(texel[i].a) +
                         " index " + std::to_string(a.index[i]) + " off by " + std::to_string(d));
            }
        }
    }
}

// ---------------------------------------------------------------------------------------------
// Vulkan

void Vk(VkResult result) {
    if (result != VK_SUCCESS) throw std::runtime_error("Vulkan error " + std::to_string(result));
}

std::vector<u32> LoadSpv(const char* variable) {
    const char* path = std::getenv(variable);
    if (!path) throw std::runtime_error(std::string("Missing ") + variable);
    std::ifstream file(path, std::ios::binary | std::ios::ate);
    if (!file) throw std::runtime_error(std::string("Missing compiled production shader ") + path);
    std::vector<u32> words(static_cast<size_t>(file.tellg()) / 4);
    file.seekg(0);
    file.read(reinterpret_cast<char*>(words.data()), static_cast<std::streamsize>(words.size() * 4));
    return words;
}

struct Buffer {
    VkBuffer buffer{};
    VkDeviceMemory memory{};
    void* mapped{};
};

struct Texture {
    VkImage image{};
    VkDeviceMemory memory{};
    VkImageView view{};
};

struct Pass {
    VkDescriptorSetLayout set_layout{};
    VkPipelineLayout layout{};
    VkShaderModule module{};
    VkPipeline pipeline{};
};

// The production ASTC decoder's push constants (AstcPushConstants in vk_compute_pass.cpp).
struct AstcParams {
    u32 block_w, block_h, layer_stride, block_size, x_shift, block_height, block_height_mask, native_tiling;
};

class GPU {
public:
    GPU() {
        const VkApplicationInfo app{VK_STRUCTURE_TYPE_APPLICATION_INFO, nullptr, "bc-encoder", 1, "harness", 1,
                                    VK_API_VERSION_1_1};
        const VkInstanceCreateInfo ici{VK_STRUCTURE_TYPE_INSTANCE_CREATE_INFO, nullptr, 0, &app, 0, nullptr, 0, nullptr};
        Vk(vkCreateInstance(&ici, nullptr, &instance));
        u32 count = 0;
        Vk(vkEnumeratePhysicalDevices(instance, &count, nullptr));
        if (!count) throw std::runtime_error("No Vulkan device: GPU test NOT run");
        std::vector<VkPhysicalDevice> devices(count);
        Vk(vkEnumeratePhysicalDevices(instance, &count, devices.data()));
        physical = devices[0];
        VkPhysicalDeviceProperties properties;
        vkGetPhysicalDeviceProperties(physical, &properties);
        std::cout << "bc-encoder Vulkan device: " << properties.deviceName << '\n';
        VkPhysicalDeviceFeatures supported;
        vkGetPhysicalDeviceFeatures(physical, &supported);
        // The ASTC decoder writes through a storage image without a format qualifier.
        if (!supported.shaderStorageImageWriteWithoutFormat) {
            throw std::runtime_error("Device lacks shaderStorageImageWriteWithoutFormat");
        }
        VkFormatProperties rgba;
        vkGetPhysicalDeviceFormatProperties(physical, VK_FORMAT_R8G8B8A8_UNORM, &rgba);
        if (!(rgba.optimalTilingFeatures & VK_FORMAT_FEATURE_STORAGE_IMAGE_BIT)) {
            throw std::runtime_error("R8G8B8A8_UNORM is not a storage image on this device");
        }
        vkGetPhysicalDeviceMemoryProperties(physical, &memory_properties);
        vkGetPhysicalDeviceQueueFamilyProperties(physical, &count, nullptr);
        std::vector<VkQueueFamilyProperties> families(count);
        vkGetPhysicalDeviceQueueFamilyProperties(physical, &count, families.data());
        for (; family < count; ++family) if (families[family].queueFlags & VK_QUEUE_COMPUTE_BIT) break;
        if (family == count) throw std::runtime_error("No compute queue");
        const float priority = 1;
        const VkDeviceQueueCreateInfo qci{VK_STRUCTURE_TYPE_DEVICE_QUEUE_CREATE_INFO, nullptr, 0, family, 1, &priority};
        VkPhysicalDeviceFeatures features{};
        features.shaderStorageImageWriteWithoutFormat = VK_TRUE;
        const VkDeviceCreateInfo dci{VK_STRUCTURE_TYPE_DEVICE_CREATE_INFO, nullptr, 0, 1, &qci, 0, nullptr, 0, nullptr,
                                     &features};
        Vk(vkCreateDevice(physical, &dci, nullptr, &device));
        vkGetDeviceQueue(device, family, 0, &queue);
        encoder = MakePass("BC_ENCODER_SPV", {VK_DESCRIPTOR_TYPE_STORAGE_IMAGE, VK_DESCRIPTOR_TYPE_STORAGE_BUFFER},
                           sizeof(BcT::EncoderParams));
        decoder = MakePass("ASTC_DECODER_SPV", {VK_DESCRIPTOR_TYPE_STORAGE_BUFFER, VK_DESCRIPTOR_TYPE_STORAGE_IMAGE},
                           sizeof(AstcParams));
        const VkDescriptorPoolSize sizes[]{{VK_DESCRIPTOR_TYPE_STORAGE_BUFFER, 64}, {VK_DESCRIPTOR_TYPE_STORAGE_IMAGE, 64}};
        const VkDescriptorPoolCreateInfo dpci{VK_STRUCTURE_TYPE_DESCRIPTOR_POOL_CREATE_INFO, nullptr, 0, 32, 2, sizes};
        Vk(vkCreateDescriptorPool(device, &dpci, nullptr, &pool));
        const VkCommandPoolCreateInfo cp{VK_STRUCTURE_TYPE_COMMAND_POOL_CREATE_INFO, nullptr,
                                         VK_COMMAND_POOL_CREATE_RESET_COMMAND_BUFFER_BIT, family};
        Vk(vkCreateCommandPool(device, &cp, nullptr, &command_pool));
        const VkCommandBufferAllocateInfo cb{VK_STRUCTURE_TYPE_COMMAND_BUFFER_ALLOCATE_INFO, nullptr, command_pool,
                                             VK_COMMAND_BUFFER_LEVEL_PRIMARY, 1};
        Vk(vkAllocateCommandBuffers(device, &cb, &command));
    }
    ~GPU() {
        vkDeviceWaitIdle(device);
        vkDestroyCommandPool(device, command_pool, nullptr);
        vkDestroyDescriptorPool(device, pool, nullptr);
        for (Pass* p : {&encoder, &decoder}) {
            vkDestroyPipeline(device, p->pipeline, nullptr);
            vkDestroyShaderModule(device, p->module, nullptr);
            vkDestroyPipelineLayout(device, p->layout, nullptr);
            vkDestroyDescriptorSetLayout(device, p->set_layout, nullptr);
        }
        vkDestroyDevice(device, nullptr);
        vkDestroyInstance(instance, nullptr);
    }

    /// Encodes every layer of `img` (one level) with the production encoder.
    std::vector<u8> Encode(const Image& img, bool bc3) {
        const size_t pixel_bytes = img.pixels.size();
        Buffer upload = MakeBuffer(pixel_bytes, VK_BUFFER_USAGE_TRANSFER_SRC_BIT);
        std::memcpy(upload.mapped, img.pixels.data(), pixel_bytes);
        Texture tex = MakeTexture(img.width, img.height, img.layers);
        const u64 out_bytes = BcT::LevelBytes(img.width, img.height, img.layers, bc3);
        // A leading pad exercises out_offset; it must stay untouched.
        const u64 pad = 64;
        Buffer out = MakeBuffer(pad + out_bytes + 64, VK_BUFFER_USAGE_STORAGE_BUFFER_BIT);
        std::memset(out.mapped, 0xcd, pad + out_bytes + 64);
        Begin();
        ImageBarrier(tex.image, VK_IMAGE_LAYOUT_UNDEFINED, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, 0,
                     VK_ACCESS_TRANSFER_WRITE_BIT, VK_PIPELINE_STAGE_TOP_OF_PIPE_BIT, VK_PIPELINE_STAGE_TRANSFER_BIT);
        const VkBufferImageCopy copy{0, 0, 0, {VK_IMAGE_ASPECT_COLOR_BIT, 0, 0, img.layers}, {0, 0, 0},
                                     {img.width, img.height, 1}};
        vkCmdCopyBufferToImage(command, upload.buffer, tex.image, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, 1, &copy);
        ImageBarrier(tex.image, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, VK_IMAGE_LAYOUT_GENERAL,
                     VK_ACCESS_TRANSFER_WRITE_BIT, VK_ACCESS_SHADER_READ_BIT, VK_PIPELINE_STAGE_TRANSFER_BIT,
                     VK_PIPELINE_STAGE_COMPUTE_SHADER_BIT);
        RecordEncode(tex, img, bc3, out, pad);
        EndAndWait();
        std::vector<u8> result(out_bytes);
        const u8* mapped = static_cast<const u8*>(out.mapped);
        std::memcpy(result.data(), mapped + pad, out_bytes);
        for (u64 i = 0; i < pad; ++i) REQUIRE(mapped[i] == 0xcd);
        for (u64 i = 0; i < 64; ++i) REQUIRE(mapped[pad + out_bytes + i] == 0xcd);
        Destroy(upload);
        Destroy(out);
        Destroy(tex);
        return result;
    }

    /// The production ASTC decoder writes `astc` into an R8G8B8A8_UNORM storage image (the temporary
    /// of 7.11.12), the encoder reads it. Returns the decoded texels and the BC blocks.
    std::pair<Image, std::vector<u8>> DecodeAndEncode(const std::vector<u8>& astc, u32 width, u32 height,
                                                      u32 layers, const AstcParams& params, bool bc3) {
        Buffer input = MakeBuffer(astc.size(), VK_BUFFER_USAGE_STORAGE_BUFFER_BIT);
        std::memcpy(input.mapped, astc.data(), astc.size());
        Texture tex = MakeTexture(width, height, layers);
        const u64 out_bytes = BcT::LevelBytes(width, height, layers, bc3);
        Buffer out = MakeBuffer(out_bytes, VK_BUFFER_USAGE_STORAGE_BUFFER_BIT);
        Buffer readback = MakeBuffer(size_t{width} * height * layers * 4, VK_BUFFER_USAGE_TRANSFER_DST_BIT);
        Begin();
        // The temporary's previous content does not matter: the transition starts from UNDEFINED.
        ImageBarrier(tex.image, VK_IMAGE_LAYOUT_UNDEFINED, VK_IMAGE_LAYOUT_GENERAL, 0,
                     VK_ACCESS_SHADER_WRITE_BIT, VK_PIPELINE_STAGE_TOP_OF_PIPE_BIT, VK_PIPELINE_STAGE_COMPUTE_SHADER_BIT);
        VkDescriptorSet set = Allocate(decoder);
        const VkDescriptorBufferInfo binfo{input.buffer, 0, VK_WHOLE_SIZE};
        const VkDescriptorImageInfo iinfo{VK_NULL_HANDLE, tex.view, VK_IMAGE_LAYOUT_GENERAL};
        Write(set, 0, VK_DESCRIPTOR_TYPE_STORAGE_BUFFER, &binfo, nullptr);
        Write(set, 1, VK_DESCRIPTOR_TYPE_STORAGE_IMAGE, nullptr, &iinfo);
        vkCmdBindPipeline(command, VK_PIPELINE_BIND_POINT_COMPUTE, decoder.pipeline);
        vkCmdBindDescriptorSets(command, VK_PIPELINE_BIND_POINT_COMPUTE, decoder.layout, 0, 1, &set, 0, nullptr);
        vkCmdPushConstants(command, decoder.layout, VK_SHADER_STAGE_COMPUTE_BIT, 0, sizeof(params), &params);
        const u32 bx = (width + params.block_w - 1) / params.block_w, by = (height + params.block_h - 1) / params.block_h;
        vkCmdDispatch(command, (bx + 7) / 8, (by + 7) / 8, layers);
        ImageBarrier(tex.image, VK_IMAGE_LAYOUT_GENERAL, VK_IMAGE_LAYOUT_GENERAL, VK_ACCESS_SHADER_WRITE_BIT,
                     VK_ACCESS_SHADER_READ_BIT | VK_ACCESS_TRANSFER_READ_BIT, VK_PIPELINE_STAGE_COMPUTE_SHADER_BIT,
                     VK_PIPELINE_STAGE_COMPUTE_SHADER_BIT | VK_PIPELINE_STAGE_TRANSFER_BIT);
        Image probe(width, height, layers);
        RecordEncode(tex, probe, bc3, out, 0);
        const VkBufferImageCopy copy{0, 0, 0, {VK_IMAGE_ASPECT_COLOR_BIT, 0, 0, layers}, {0, 0, 0}, {width, height, 1}};
        vkCmdCopyImageToBuffer(command, tex.image, VK_IMAGE_LAYOUT_GENERAL, readback.buffer, 1, &copy);
        const VkMemoryBarrier host{VK_STRUCTURE_TYPE_MEMORY_BARRIER, nullptr, VK_ACCESS_TRANSFER_WRITE_BIT,
                                   VK_ACCESS_HOST_READ_BIT};
        vkCmdPipelineBarrier(command, VK_PIPELINE_STAGE_TRANSFER_BIT, VK_PIPELINE_STAGE_HOST_BIT, 0, 1, &host, 0,
                             nullptr, 0, nullptr);
        EndAndWait();
        Image decoded(width, height, layers);
        std::memcpy(decoded.pixels.data(), readback.mapped, decoded.pixels.size());
        std::vector<u8> blocks(out_bytes);
        std::memcpy(blocks.data(), out.mapped, out_bytes);
        Destroy(input);
        Destroy(out);
        Destroy(readback);
        Destroy(tex);
        return {std::move(decoded), std::move(blocks)};
    }

private:
    Pass MakePass(const char* spv_variable, std::vector<VkDescriptorType> types, u32 push_size) {
        Pass p;
        std::vector<VkDescriptorSetLayoutBinding> bindings;
        for (u32 i = 0; i < types.size(); ++i) bindings.push_back({i, types[i], 1, VK_SHADER_STAGE_COMPUTE_BIT, nullptr});
        const VkDescriptorSetLayoutCreateInfo lci{VK_STRUCTURE_TYPE_DESCRIPTOR_SET_LAYOUT_CREATE_INFO, nullptr, 0,
                                                  static_cast<u32>(bindings.size()), bindings.data()};
        Vk(vkCreateDescriptorSetLayout(device, &lci, nullptr, &p.set_layout));
        const VkPushConstantRange range{VK_SHADER_STAGE_COMPUTE_BIT, 0, push_size};
        const VkPipelineLayoutCreateInfo plci{VK_STRUCTURE_TYPE_PIPELINE_LAYOUT_CREATE_INFO, nullptr, 0, 1,
                                              &p.set_layout, 1, &range};
        Vk(vkCreatePipelineLayout(device, &plci, nullptr, &p.layout));
        const auto words = LoadSpv(spv_variable);
        const VkShaderModuleCreateInfo smci{VK_STRUCTURE_TYPE_SHADER_MODULE_CREATE_INFO, nullptr, 0, words.size() * 4,
                                            words.data()};
        Vk(vkCreateShaderModule(device, &smci, nullptr, &p.module));
        const VkPipelineShaderStageCreateInfo stage{VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO, nullptr, 0,
                                                    VK_SHADER_STAGE_COMPUTE_BIT, p.module, "main", nullptr};
        const VkComputePipelineCreateInfo cpci{VK_STRUCTURE_TYPE_COMPUTE_PIPELINE_CREATE_INFO, nullptr, 0, stage,
                                               p.layout, VK_NULL_HANDLE, 0};
        Vk(vkCreateComputePipelines(device, VK_NULL_HANDLE, 1, &cpci, nullptr, &p.pipeline));
        return p;
    }

    void RecordEncode(const Texture& tex, const Image& img, bool bc3, const Buffer& out, u64 pad) {
        VkDescriptorSet set = Allocate(encoder);
        const VkDescriptorImageInfo iinfo{VK_NULL_HANDLE, tex.view, VK_IMAGE_LAYOUT_GENERAL};
        const VkDescriptorBufferInfo binfo{out.buffer, 0, VK_WHOLE_SIZE};
        Write(set, 0, VK_DESCRIPTOR_TYPE_STORAGE_IMAGE, nullptr, &iinfo);
        Write(set, 1, VK_DESCRIPTOR_TYPE_STORAGE_BUFFER, &binfo, nullptr);
        // The same function the production pass takes its constants from.
        const BcT::EncoderParams params = BcT::MakeEncoderParams(img.width, img.height, bc3, pad);
        vkCmdBindPipeline(command, VK_PIPELINE_BIND_POINT_COMPUTE, encoder.pipeline);
        vkCmdBindDescriptorSets(command, VK_PIPELINE_BIND_POINT_COMPUTE, encoder.layout, 0, 1, &set, 0, nullptr);
        vkCmdPushConstants(command, encoder.layout, VK_SHADER_STAGE_COMPUTE_BIT, 0, sizeof(params), &params);
        vkCmdDispatch(command, (params.blocks_x + 7) / 8, (params.blocks_y + 7) / 8, img.layers);
        const VkMemoryBarrier host{VK_STRUCTURE_TYPE_MEMORY_BARRIER, nullptr, VK_ACCESS_SHADER_WRITE_BIT,
                                   VK_ACCESS_HOST_READ_BIT};
        vkCmdPipelineBarrier(command, VK_PIPELINE_STAGE_COMPUTE_SHADER_BIT, VK_PIPELINE_STAGE_HOST_BIT, 0, 1, &host, 0,
                             nullptr, 0, nullptr);
    }

    VkDescriptorSet Allocate(const Pass& p) {
        VkDescriptorSet set;
        const VkDescriptorSetAllocateInfo sai{VK_STRUCTURE_TYPE_DESCRIPTOR_SET_ALLOCATE_INFO, nullptr, pool, 1,
                                             &p.set_layout};
        Vk(vkAllocateDescriptorSets(device, &sai, &set));
        return set;
    }

    void Write(VkDescriptorSet set, u32 binding, VkDescriptorType type, const VkDescriptorBufferInfo* b,
               const VkDescriptorImageInfo* i) {
        const VkWriteDescriptorSet w{VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET, nullptr, set, binding, 0, 1, type, i, b,
                                     nullptr};
        vkUpdateDescriptorSets(device, 1, &w, 0, nullptr);
    }

    void Begin() {
        Vk(vkResetDescriptorPool(device, pool, 0));
        Vk(vkResetCommandBuffer(command, 0));
        const VkCommandBufferBeginInfo begin{VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO, nullptr,
                                             VK_COMMAND_BUFFER_USAGE_ONE_TIME_SUBMIT_BIT, nullptr};
        Vk(vkBeginCommandBuffer(command, &begin));
    }

    void EndAndWait() {
        Vk(vkEndCommandBuffer(command));
        const VkSubmitInfo submit{VK_STRUCTURE_TYPE_SUBMIT_INFO, nullptr, 0, nullptr, nullptr, 1, &command, 0, nullptr};
        Vk(vkQueueSubmit(queue, 1, &submit, VK_NULL_HANDLE));
        Vk(vkQueueWaitIdle(queue));
    }

    void ImageBarrier(VkImage image, VkImageLayout from, VkImageLayout to, VkAccessFlags src, VkAccessFlags dst,
                      VkPipelineStageFlags src_stage, VkPipelineStageFlags dst_stage) {
        const VkImageMemoryBarrier b{VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER, nullptr, src, dst, from, to,
                                     VK_QUEUE_FAMILY_IGNORED, VK_QUEUE_FAMILY_IGNORED, image,
                                     {VK_IMAGE_ASPECT_COLOR_BIT, 0, VK_REMAINING_MIP_LEVELS, 0,
                                      VK_REMAINING_ARRAY_LAYERS}};
        vkCmdPipelineBarrier(command, src_stage, dst_stage, 0, 0, nullptr, 0, nullptr, 1, &b);
    }

    u32 MemoryType(u32 bits, VkMemoryPropertyFlags flags) const {
        for (u32 type = 0; type < memory_properties.memoryTypeCount; ++type) {
            if ((bits & (1U << type)) && (memory_properties.memoryTypes[type].propertyFlags & flags) == flags) {
                return type;
            }
        }
        throw std::runtime_error("No suitable memory type");
    }

    Buffer MakeBuffer(size_t size, VkBufferUsageFlags usage) {
        Buffer b;
        const VkBufferCreateInfo ci{VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO, nullptr, 0, size, usage,
                                    VK_SHARING_MODE_EXCLUSIVE, 0, nullptr};
        Vk(vkCreateBuffer(device, &ci, nullptr, &b.buffer));
        VkMemoryRequirements req;
        vkGetBufferMemoryRequirements(device, b.buffer, &req);
        const VkMemoryAllocateInfo ai{VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO, nullptr, req.size,
            MemoryType(req.memoryTypeBits, VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT | VK_MEMORY_PROPERTY_HOST_COHERENT_BIT)};
        Vk(vkAllocateMemory(device, &ai, nullptr, &b.memory));
        Vk(vkBindBufferMemory(device, b.buffer, b.memory, 0));
        Vk(vkMapMemory(device, b.memory, 0, VK_WHOLE_SIZE, 0, &b.mapped));
        return b;
    }

    Texture MakeTexture(u32 width, u32 height, u32 layers) {
        Texture t;
        const VkImageCreateInfo ci{VK_STRUCTURE_TYPE_IMAGE_CREATE_INFO, nullptr, 0, VK_IMAGE_TYPE_2D,
            VK_FORMAT_R8G8B8A8_UNORM, {width, height, 1}, 1, layers, VK_SAMPLE_COUNT_1_BIT, VK_IMAGE_TILING_OPTIMAL,
            VK_IMAGE_USAGE_STORAGE_BIT | VK_IMAGE_USAGE_TRANSFER_DST_BIT | VK_IMAGE_USAGE_TRANSFER_SRC_BIT,
            VK_SHARING_MODE_EXCLUSIVE, 0, nullptr, VK_IMAGE_LAYOUT_UNDEFINED};
        Vk(vkCreateImage(device, &ci, nullptr, &t.image));
        VkMemoryRequirements req;
        vkGetImageMemoryRequirements(device, t.image, &req);
        const VkMemoryAllocateInfo ai{VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO, nullptr, req.size,
                                      MemoryType(req.memoryTypeBits, 0)};
        Vk(vkAllocateMemory(device, &ai, nullptr, &t.memory));
        Vk(vkBindImageMemory(device, t.image, t.memory, 0));
        const VkImageViewCreateInfo vci{VK_STRUCTURE_TYPE_IMAGE_VIEW_CREATE_INFO, nullptr, 0, t.image,
            VK_IMAGE_VIEW_TYPE_2D_ARRAY, VK_FORMAT_R8G8B8A8_UNORM, {},
            {VK_IMAGE_ASPECT_COLOR_BIT, 0, 1, 0, layers}};
        Vk(vkCreateImageView(device, &vci, nullptr, &t.view));
        return t;
    }

    void Destroy(Buffer& b) {
        vkUnmapMemory(device, b.memory);
        vkDestroyBuffer(device, b.buffer, nullptr);
        vkFreeMemory(device, b.memory, nullptr);
    }
    void Destroy(Texture& t) {
        vkDestroyImageView(device, t.view, nullptr);
        vkDestroyImage(device, t.image, nullptr);
        vkFreeMemory(device, t.memory, nullptr);
    }

    VkInstance instance{};
    VkPhysicalDevice physical{};
    VkPhysicalDeviceMemoryProperties memory_properties{};
    VkDevice device{};
    VkQueue queue{};
    u32 family{};
    Pass encoder, decoder;
    VkDescriptorPool pool{};
    VkCommandPool command_pool{};
    VkCommandBuffer command{};
};

GPU& Device() {
    static GPU gpu;
    return gpu;
}

// Encodes `img` on the GPU and checks every block; returns the failures (empty on success).
Failures EncodeAndCheck(const Image& img, bool bc3) {
    const auto bytes = Device().Encode(img, bc3);
    Failures fail;
    const u32 bx = (img.width + 3) / 4, by = (img.height + 3) / 4;
    for (u32 layer = 0; layer < img.layers; ++layer) {
        for (u32 y = 0; y < by; ++y) {
            for (u32 x = 0; x < bx; ++x) {
                const size_t block = (size_t{layer} * by + y) * bx + x;
                CheckBlock(img, layer, x, y, bytes.data() + block * BcT::BlockBytes(bc3), bc3, fail);
            }
        }
    }
    return fail;
}

void RequireClean(const Failures& fail) {
    // The first failures go into the checked expression itself, so the report (and the mutation
    // runner) can name the property that failed.
    std::string failures;
    for (size_t i = 0; i < std::min<size_t>(fail.list.size(), 8); ++i) failures += fail.list[i] + "; ";
    if (!fail.list.empty()) {
        failures += std::to_string(fail.list.size()) + " failures in " + std::to_string(fail.blocks) + " blocks";
    }
    CHECK(fail.blocks > 0);
    CHECK(failures == "");
}

Image Fill(u32 w, u32 h, u32 layers, auto&& f) {
    Image img(w, h, layers);
    for (u32 l = 0; l < layers; ++l)
        for (u32 y = 0; y < h; ++y)
            for (u32 x = 0; x < w; ++x) img.Set(x, y, l, f(x, y, l));
    return img;
}

void BothFormats(const Image& img) {
    for (const bool bc3 : {false, true}) {
        INFO((bc3 ? "BC3" : "BC1"));
        RequireClean(EncodeAndCheck(img, bc3));
    }
}

// Hand-written block bytes for the reference decoder's self-check.
std::array<u8, 8> Bc1Block(u16 c0, u16 c1, u32 indices) {
    return {static_cast<u8>(c0), static_cast<u8>(c0 >> 8), static_cast<u8>(c1), static_cast<u8>(c1 >> 8),
            static_cast<u8>(indices), static_cast<u8>(indices >> 8), static_cast<u8>(indices >> 16),
            static_cast<u8>(indices >> 24)};
}

std::array<u8, 16> Bc3Block(u8 a0, u8 a1, u64 alpha_indices, u16 c0, u16 c1, u32 indices) {
    std::array<u8, 16> b{};
    b[0] = a0;
    b[1] = a1;
    for (int i = 0; i < 6; ++i) b[2 + i] = static_cast<u8>(alpha_indices >> (8 * i));
    const auto color = Bc1Block(c0, c1, indices);
    std::copy(color.begin(), color.end(), b.begin() + 8);
    return b;
}

u64 RepeatAlphaIndex(u64 index) {
    u64 bits = 0;
    for (int i = 0; i < 16; ++i) bits |= index << (3 * i);
    return bits;
}

} // namespace

// ---------------------------------------------------------------------------------------------
// The reference decoder against blocks written by hand (7.11.7).

TEST_CASE("BC reference decoder reads hand-written blocks", "[bc-encoder-ref]") {
    // BC1, c0 > c1: four colours; index i at texel i % 4.
    const auto four = Bc1Block(0xF800, 0x001F, 0xE4E4E4E4); // indices 0,1,2,3 repeating
    auto d = DecodeBlock(four.data(), false);
    CHECK(d[0] == Rgba{255, 0, 0, 255});
    CHECK(d[1] == Rgba{0, 0, 255, 255});
    CHECK(d[2] == Rgba{170, 0, 85, 255});
    CHECK(d[3] == Rgba{85, 0, 170, 255});
    // BC1, c0 == c1: three colours, index 3 transparent black.
    const auto three = Bc1Block(0x07E0, 0x07E0, 0xE4E4E4E4);
    d = DecodeBlock(three.data(), false);
    CHECK(d[0] == Rgba{0, 255, 0, 255});
    CHECK(d[2] == Rgba{0, 255, 0, 255});
    CHECK(d[3] == Rgba{0, 0, 0, 0});
    // BC1, c0 < c1: three colours, midpoint at index 2.
    const auto mid = Bc1Block(0x0000, 0xFFFF, 0xE4E4E4E4);
    d = DecodeBlock(mid.data(), false);
    CHECK(d[2] == Rgba{127, 127, 127, 255});
    CHECK(d[3].a == 0);
    // BC3, c0 == c1: the colour stays four-colour, index 3 is the colour and opaque.
    const auto bc3_equal = Bc3Block(255, 255, 0, 0x07E0, 0x07E0, 0xFFFFFFFF);
    d = DecodeBlock(bc3_equal.data(), true);
    CHECK(d[5] == Rgba{0, 255, 0, 255});
    CHECK(!IdealColors(ReadColor(bc3_equal.data() + 8), true).entry.empty());
    CHECK(IdealColors(ReadColor(bc3_equal.data() + 8), true).opaque == 4);
    CHECK(IdealColors(ReadColor(three.data()), false).opaque == 3);
    // BC3 alpha, a0 > a1: eight values.
    const auto eight = Bc3Block(255, 0, RepeatAlphaIndex(2), 0, 0, 0);
    d = DecodeBlock(eight.data(), true);
    CHECK(d[7].a == 219); // (6*255 + 0)/7 = 218.57
    CHECK(ReadAlpha(eight.data()).index[15] == 2);
    // BC3 alpha, a0 <= a1 (including equal): six values, 6 is 0 and 7 is 255.
    for (const u64 index : {6ULL, 7ULL}) {
        const auto six = Bc3Block(128, 128, RepeatAlphaIndex(index), 0, 0, 0);
        d = DecodeBlock(six.data(), true);
        CHECK(d[9].a == (index == 6 ? 0 : 255));
        const auto pal = IdealAlpha(ReadAlpha(six.data()));
        CHECK(pal[0] == 128);
        CHECK(pal[5] == 128);
        CHECK(pal[6] == 0);
        CHECK(pal[7] == 255);
    }
    const auto six_ramp = Bc3Block(0, 100, RepeatAlphaIndex(3), 0, 0, 0);
    CHECK(DecodeBlock(six_ramp.data(), true)[0].a == 40); // (3*0 + 2*100)/5
    // Bit packing across the 32-bit boundary of the alpha indices (texel 5 straddles it).
    std::array<u8, 16> straddle = Bc3Block(200, 100, u64{5} << 15, 0, 0, 0);
    CHECK(ReadAlpha(straddle.data()).index[5] == 5);
    CHECK(ReadAlpha(straddle.data()).index[4] == 0);
}

TEST_CASE("BC oracle accepts the endpoint model and refuses others", "[bc-encoder-ref]") {
    // Grey ramp 0..255 in one block: amplitude 255 on every channel, inset 255/16.
    std::vector<std::array<int, 3>> ramp;
    for (int i = 0; i < 16; ++i) ramp.push_back({i * 17, i * 17, i * 17});
    const auto pairs = ModelPairs(ramp);
    // e0 = 255 - 15.9375 = 239.06 (0.9375) -> R 29.06 -> 29, G 59.06 -> 59; e1 = 15.94 -> R 1.94 -> 2, G 3.94 -> 4.
    CHECK(pairs.contains(Unordered((29 << 11) | (59 << 5) | 29, (2 << 11) | (4 << 5) | 2)));
    // An inset of /4 gives e0 = 191.25 -> R 23, G 47: refused.
    CHECK(!pairs.contains(Unordered((23 << 11) | (47 << 5) | 23, (8 << 11) | (16 << 5) | 8)));
    CHECK(Representable({132, 130, 132}));
    CHECK(!Representable({133, 130, 132}));
}

// ---------------------------------------------------------------------------------------------
// Cases of 7.11.1, 7.11.7 and 7.11.9 on the production shader.

TEST_CASE("BC encoder single colour", "[bc-encoder-gpu]") {
    // Representable (property 4) and not representable.
    BothFormats(Fill(8, 8, 1, [](u32, u32, u32) { return Rgba{132, 130, 66, 255}; }));
    BothFormats(Fill(8, 8, 1, [](u32, u32, u32) { return Rgba{133, 131, 67, 200}; }));
}

TEST_CASE("BC encoder opaque red constant is degenerate in BC1", "[bc-encoder-gpu]") {
    const Image img = Fill(4, 4, 1, [](u32, u32, u32) { return Rgba{255, 0, 0, 255}; });
    RequireClean(EncodeAndCheck(img, false));
    const auto bytes = Device().Encode(img, false);
    const ColorFields f = ReadColor(bytes.data());
    CHECK(f.c0 == 0xF800);
    CHECK(f.c1 == 0xF800);
}

TEST_CASE("BC encoder gradient along one axis", "[bc-encoder-gpu]") {
    BothFormats(Fill(16, 16, 1, [](u32 x, u32 y, u32) {
        return Rgba{static_cast<int>(x * 16), 40, static_cast<int>(255 - y * 16), 255};
    }));
}

TEST_CASE("BC encoder opaque grey ramp 0 to 255", "[bc-encoder-gpu]") {
    BothFormats(Fill(4, 4, 1, [](u32 x, u32 y, u32) {
        const int v = static_cast<int>((y * 4 + x) * 17);
        return Rgba{v, v, v, 255};
    }));
}

TEST_CASE("BC encoder two colour groups", "[bc-encoder-gpu]") {
    BothFormats(Fill(8, 8, 1, [](u32 x, u32 y, u32) {
        return (x + y) % 2 ? Rgba{200, 30, 60, 255} : Rgba{20, 180, 220, 255};
    }));
}

TEST_CASE("BC encoder anticorrelated channels", "[bc-encoder-gpu]") {
    BothFormats(Fill(4, 4, 1, [](u32 x, u32 y, u32) {
        const int i = static_cast<int>(y * 4 + x);
        return Rgba{i * 16, 255 - i * 16, 100, 255};
    }));
}

TEST_CASE("BC encoder binary alpha", "[bc-encoder-gpu]") {
    BothFormats(Fill(8, 8, 1, [](u32 x, u32 y, u32) {
        return Rgba{static_cast<int>(x * 30), static_cast<int>(y * 30), 90, (x ^ y) & 1 ? 0 : 255};
    }));
}

TEST_CASE("BC encoder BC1 alpha 127 and 128 in one block", "[bc-encoder-gpu]") {
    RequireClean(EncodeAndCheck(Fill(4, 4, 1, [](u32 x, u32 y, u32) {
        return Rgba{static_cast<int>(x * 60), 120, static_cast<int>(y * 60), (x + y) % 2 ? 127 : 128};
    }), false));
}

TEST_CASE("BC encoder BC1 fully transparent block", "[bc-encoder-gpu]") {
    RequireClean(EncodeAndCheck(Fill(4, 4, 1, [](u32 x, u32, u32) {
        return Rgba{static_cast<int>(x * 60), 10, 10, 0};
    }), false));
}

TEST_CASE("BC encoder alpha ramp", "[bc-encoder-gpu]") {
    RequireClean(EncodeAndCheck(Fill(4, 4, 1, [](u32 x, u32 y, u32) {
        return Rgba{90, 90, 90, static_cast<int>((y * 4 + x) * 17)};
    }), true));
}

TEST_CASE("BC encoder BC3 red alpha 0 and green alpha 255", "[bc-encoder-gpu]") {
    RequireClean(EncodeAndCheck(Fill(4, 4, 1, [](u32 x, u32 y, u32) {
        return (y * 4 + x) < 8 ? Rgba{255, 0, 0, 0} : Rgba{0, 255, 0, 255};
    }), true));
}

TEST_CASE("BC encoder BC3 alpha 0 255 and 91", "[bc-encoder-gpu]") {
    RequireClean(EncodeAndCheck(Fill(4, 4, 1, [](u32 x, u32 y, u32) {
        const int i = static_cast<int>(y * 4 + x);
        return Rgba{60, 60, 60, i < 5 ? 0 : (i < 10 ? 255 : 91)};
    }), true));
}

TEST_CASE("BC encoder BC3 constant alpha 128", "[bc-encoder-gpu]") {
    const Image img = Fill(4, 4, 1, [](u32, u32, u32) { return Rgba{255, 0, 0, 128}; });
    RequireClean(EncodeAndCheck(img, true));
    const AlphaFields a = ReadAlpha(Device().Encode(img, true).data());
    CHECK(a.a0 == 128);
    CHECK(a.a1 == 128);
}

TEST_CASE("BC encoder edge blocks of a width and height not multiple of 4", "[bc-encoder-gpu]") {
    // 13x7: the last column of blocks covers one texel, the last row three. Two layers.
    BothFormats(Fill(13, 7, 2, [](u32 x, u32 y, u32 l) {
        return Rgba{static_cast<int>(x * 19), static_cast<int>(y * 35), static_cast<int>(l * 200),
                    static_cast<int>((x * 7 + y * 31 + l * 50) % 256)};
    }));
    // A 1x1 level and a 2x3 level (the tail of a mip chain).
    BothFormats(Fill(1, 1, 1, [](u32, u32, u32) { return Rgba{12, 200, 99, 77}; }));
    BothFormats(Fill(2, 3, 1, [](u32 x, u32 y, u32) {
        return Rgba{static_cast<int>(x * 200), static_cast<int>(y * 100), 30, 255};
    }));
}

TEST_CASE("BC encoder random blocks", "[bc-encoder-gpu]") {
    // Fixed seeds; loose colours, two endpoints with noise, constants, and repeated values that force
    // ties, with alpha opaque, binary, near the BC1 threshold or free.
    for (const u32 seed : {11U, 12U, 13U, 14U}) {
        std::mt19937 rng(seed);
        auto byte = [&](int lo = 0, int hi = 255) { return std::uniform_int_distribution<int>(lo, hi)(rng); };
        Image img(64, 64, 2);
        for (u32 l = 0; l < 2; ++l) {
            for (u32 by = 0; by < 16; ++by) {
                for (u32 bx = 0; bx < 16; ++bx) {
                    const int kind = byte(0, 4), alpha_kind = byte(0, 3);
                    const Rgba a{byte(), byte(), byte(), 0}, b{byte(), byte(), byte(), 0};
                    const std::array<int, 4> few{byte(), byte(), byte(), byte()};
                    for (u32 y = 0; y < 4; ++y) {
                        for (u32 x = 0; x < 4; ++x) {
                            Rgba c{};
                            switch (kind) {
                            case 0: c = {byte(), byte(), byte(), 0}; break;
                            case 1: {
                                const double t = byte(0, 1000) / 1000.0;
                                auto mix = [&](int p, int q) {
                                    return std::clamp(static_cast<int>(p + (q - p) * t) + byte(-6, 6), 0, 255);
                                };
                                c = {mix(a.r, b.r), mix(a.g, b.g), mix(a.b, b.b), 0};
                                break;
                            }
                            case 2: c = a; break;
                            case 3: c = byte(0, 1) ? a : b; break;
                            default: c = {few[byte(0, 3)], few[byte(0, 3)], few[byte(0, 3)], 0}; break;
                            }
                            switch (alpha_kind) {
                            case 0: c.a = 255; break;
                            case 1: c.a = byte(0, 1) ? 255 : 0; break;
                            case 2: c.a = byte(120, 135); break;
                            default: c.a = byte(); break;
                            }
                            img.Set(bx * 4 + x, by * 4 + y, l, c);
                        }
                    }
                }
            }
        }
        BothFormats(img);
    }
}

// ---------------------------------------------------------------------------------------------
// The two ends together (7.11-D1): ASTC blocks known to the production decoder, through the
// R8G8B8A8_UNORM temporary, to BC. A two-layer array; the bytes must not pass through a gamma curve.

namespace {
// Block-linear byte offset of a 16-byte ASTC block inside the first GOB of a layer (the decoder's
// SwizzleOffset without native tiling; the image fits one GOB: 4 blocks wide, 8 rows).
u32 GobOffset(u32 bx, u32 by) {
    const u32 x = bx * 16, y = by;
    return ((x & 32) << 3) | ((y & 6) << 5) | ((x & 16) << 1) | ((y & 1) << 4) | (x & 15);
}

// An LDR void-extent block: the whole 4x4 block is one RGBA colour, given in 16 bits per channel.
std::array<u8, 16> VoidExtent(Rgba c) {
    std::array<u8, 16> block{};
    const u64 low = 0xFFFFFFFFFFFFFDFCULL; // block mode 0x1FC, LDR, reserved bits and no extent
    std::memcpy(block.data(), &low, 8);
    const std::array<u16, 4> values{static_cast<u16>(c.r * 257), static_cast<u16>(c.g * 257),
                                     static_cast<u16>(c.b * 257), static_cast<u16>(c.a * 257)};
    std::memcpy(block.data() + 8, values.data(), 8);
    return block;
}
} // namespace

TEST_CASE("BC encoder after the production ASTC decoder on a two-layer array", "[bc-encoder-gpu]") {
    constexpr u32 width = 12, height = 8, layers = 2, blocks_x = 3, blocks_y = 2, layer_stride = 512;
    // Representable colours (5/6/5 expansions) far from what an sRGB curve would leave unchanged,
    // e.g. 132 would become 56 (linear) or 189 (sRGB) if the bytes were converted.
    auto colour = [](u32 bx, u32 by, u32 l) {
        const int r = ((bx * 5 + by * 9 + l * 13) % 32), g = ((bx * 17 + by * 3 + l * 29) % 64),
                  b = ((bx * 11 + by * 7 + l * 3 + 16) % 32);
        const int a = static_cast<int>((bx * 70 + by * 110 + l * 40 + 30) % 256);
        return Rgba{(r << 3) | (r >> 2), (g << 2) | (g >> 4), (b << 3) | (b >> 2), a};
    };
    std::vector<u8> astc(layer_stride * layers, 0);
    for (u32 l = 0; l < layers; ++l) {
        for (u32 by = 0; by < blocks_y; ++by) {
            for (u32 bx = 0; bx < blocks_x; ++bx) {
                const auto block = VoidExtent(colour(bx, by, l));
                std::memcpy(astc.data() + l * layer_stride + GobOffset(bx, by), block.data(), 16);
            }
        }
    }
    const AstcParams params{4, 4, layer_stride, layer_stride, 9, 0, 0, 0};
    // Both kinds of BC1 block must occur, or the case proves less than it says.
    u32 transparent = 0;
    for (u32 l = 0; l < layers; ++l)
        for (u32 by = 0; by < blocks_y; ++by)
            for (u32 bx = 0; bx < blocks_x; ++bx) transparent += colour(bx, by, l).a < 128;
    REQUIRE(transparent > 0);
    REQUIRE(transparent < blocks_x * blocks_y * layers);
    for (const bool bc3 : {false, true}) {
        u32 checked_blocks = 0;
        INFO((bc3 ? "BC3" : "BC1"));
        auto [decoded, blocks] = Device().DecodeAndEncode(astc, width, height, layers, params, bc3);
        // The temporary holds the ASTC colours byte for byte: no gamma conversion on the way.
        size_t mismatches = 0;
        for (u32 l = 0; l < layers; ++l)
            for (u32 y = 0; y < height; ++y)
                for (u32 x = 0; x < width; ++x) mismatches += !(decoded.Get(x, y, l) == colour(x / 4, y / 4, l));
        CHECK(mismatches == 0);
        Failures fail;
        for (u32 l = 0; l < layers; ++l) {
            for (u32 by = 0; by < blocks_y; ++by) {
                for (u32 bx = 0; bx < blocks_x; ++bx) {
                    const u8* block = blocks.data() + ((l * blocks_y + by) * blocks_x + bx) * BcT::BlockBytes(bc3);
                    CheckBlock(decoded, l, bx, by, block, bc3, fail);
                    // Each block is a representable constant: it decodes to the ASTC colour exactly
                    // (a transparent BC1 block decodes to transparent black).
                    const auto out = DecodeBlock(block, bc3);
                    const Rgba want = colour(bx, by, l);
                    const bool bc1_transparent = !bc3 && want.a < 128;
                    for (int i = 0; i < 16; ++i) {
                        CHECK(out[i].r == (bc1_transparent ? 0 : want.r));
                        CHECK(out[i].g == (bc1_transparent ? 0 : want.g));
                        CHECK(out[i].b == (bc1_transparent ? 0 : want.b));
                        CHECK(out[i].a == (bc3 ? want.a : (bc1_transparent ? 0 : 255)));
                    }
                    ++checked_blocks;
                }
            }
        }
        RequireClean(fail);
        CHECK(checked_blocks == blocks_x * blocks_y * layers);
    }
}

TEST_CASE("BC level layout adds the levels in order", "[bc-encoder-ref]") {
    // 13x7, 2 layers, 3 levels: 4x2, 2x1 and 1x1 blocks per layer.
    CHECK(BcT::LevelBytes(13, 7, 2, false) == 4 * 2 * 2 * 8);
    CHECK(BcT::LevelOffset(13, 7, 2, 1, true) == 4 * 2 * 2 * 16);
    CHECK(BcT::LevelOffset(13, 7, 2, 2, true) == (8 + 2) * 2 * 16);
    CHECK(BcT::TotalBytes(13, 7, 2, 3, false) == (8 + 2 + 1) * 2 * 8);
    CHECK(BcT::MakeEncoderParams(13, 7, true, 160).out_offset == 20);
    CHECK(BcT::MakeEncoderParams(13, 7, true, 160).blocks_x == 4);
    CHECK(BcT::MakeEncoderParams(13, 7, false, 0).blocks_y == 2);
}
