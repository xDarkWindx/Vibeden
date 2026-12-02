// SPDX-FileCopyrightText: Copyright 2026 Vibeden contributors
// SPDX-License-Identifier: GPL-3.0-or-later
#include <algorithm>
#include <array>
#include <cstring>
#include <fstream>
#include <iostream>
#include <map>
#include <stdexcept>
#include <tuple>
#include <vector>
#include <vulkan/vulkan.h>
#include <catch2/catch_test_macros.hpp>
#include "tests/video_core/query_segments_cases.h"
#include "video_core/query_cache/sample_segments.h"
using namespace VideoCommon::Samples;
using Key = QuerySegmentsCases::Key;

namespace {
void Vk(VkResult result) {
    if (result != VK_SUCCESS) throw std::runtime_error("Vulkan error " + std::to_string(result));
}
struct Buffer {
    VkBuffer buffer{};
    VkDeviceMemory memory{};
    void* mapped{};
};
class GPU {
public:
    GPU() {
        const VkApplicationInfo app{VK_STRUCTURE_TYPE_APPLICATION_INFO, nullptr, "query-segments", 1,
                                    "harness", 1, VK_API_VERSION_1_1};
        const VkInstanceCreateInfo ici{VK_STRUCTURE_TYPE_INSTANCE_CREATE_INFO, nullptr, 0, &app,
                                       0, nullptr, 0, nullptr};
        Vk(vkCreateInstance(&ici, nullptr, &instance));
        uint32_t count = 0;
        Vk(vkEnumeratePhysicalDevices(instance, &count, nullptr));
        if (!count) throw std::runtime_error("No Vulkan device: GPU test NOT run");
        std::vector<VkPhysicalDevice> devices(count);
        Vk(vkEnumeratePhysicalDevices(instance, &count, devices.data()));
        physical = devices[0];
        VkPhysicalDeviceProperties properties;
        vkGetPhysicalDeviceProperties(physical, &properties);
        std::cout << "query-segments Vulkan device: " << properties.deviceName << '\n';
        vkGetPhysicalDeviceMemoryProperties(physical, &memory_properties);
        vkGetPhysicalDeviceQueueFamilyProperties(physical, &count, nullptr);
        std::vector<VkQueueFamilyProperties> families(count);
        vkGetPhysicalDeviceQueueFamilyProperties(physical, &count, families.data());
        for (; family < count; ++family) if (families[family].queueFlags & VK_QUEUE_COMPUTE_BIT) break;
        if (family == count) throw std::runtime_error("No compute queue");
        const float priority = 1;
        const VkDeviceQueueCreateInfo qci{VK_STRUCTURE_TYPE_DEVICE_QUEUE_CREATE_INFO, nullptr, 0,
                                          family, 1, &priority};
        const VkDeviceCreateInfo dci{VK_STRUCTURE_TYPE_DEVICE_CREATE_INFO, nullptr, 0, 1, &qci,
                                    0, nullptr, 0, nullptr, nullptr};
        Vk(vkCreateDevice(physical, &dci, nullptr, &device));
        vkGetDeviceQueue(device, family, 0, &queue);
        for (auto& buffer : buffers) Allocate(buffer);
        std::array<VkDescriptorSetLayoutBinding, 3> bindings{};
        for (uint32_t i = 0; i < 3; ++i) {
            bindings[i] = {i, VK_DESCRIPTOR_TYPE_STORAGE_BUFFER, 1, VK_SHADER_STAGE_COMPUTE_BIT, nullptr};
        }
        const VkDescriptorSetLayoutCreateInfo lci{VK_STRUCTURE_TYPE_DESCRIPTOR_SET_LAYOUT_CREATE_INFO,
                                                  nullptr, 0, 3, bindings.data()};
        Vk(vkCreateDescriptorSetLayout(device, &lci, nullptr, &set_layout));
        // The 40 bytes of ReducerParams (the count, the epoch flag and the zeroing mask): the range of the production pass.
        const VkPushConstantRange range{VK_SHADER_STAGE_COMPUTE_BIT, 0, sizeof(ReducerParams)};
        const VkPipelineLayoutCreateInfo plci{VK_STRUCTURE_TYPE_PIPELINE_LAYOUT_CREATE_INFO,
                                              nullptr, 0, 1, &set_layout, 1, &range};
        Vk(vkCreatePipelineLayout(device, &plci, nullptr, &layout));
        const VkDescriptorPoolSize pool_size{VK_DESCRIPTOR_TYPE_STORAGE_BUFFER, 3};
        const VkDescriptorPoolCreateInfo dpci{VK_STRUCTURE_TYPE_DESCRIPTOR_POOL_CREATE_INFO,
                                              nullptr, 0, 1, 1, &pool_size};
        Vk(vkCreateDescriptorPool(device, &dpci, nullptr, &pool));
        const VkDescriptorSetAllocateInfo sai{VK_STRUCTURE_TYPE_DESCRIPTOR_SET_ALLOCATE_INFO,
                                             nullptr, pool, 1, &set_layout};
        Vk(vkAllocateDescriptorSets(device, &sai, &set));
        std::ifstream file(std::getenv("QUERY_SEGMENTS_SPV"), std::ios::binary | std::ios::ate);
        if (!file) throw std::runtime_error("Missing compiled production shader");
        std::vector<uint32_t> words(static_cast<size_t>(file.tellg()) / 4);
        file.seekg(0);
        file.read(reinterpret_cast<char*>(words.data()), static_cast<std::streamsize>(words.size() * 4));
        const VkShaderModuleCreateInfo smci{VK_STRUCTURE_TYPE_SHADER_MODULE_CREATE_INFO, nullptr, 0,
                                            words.size() * 4, words.data()};
        Vk(vkCreateShaderModule(device, &smci, nullptr, &module));
        const VkPipelineShaderStageCreateInfo stage{VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO,
            nullptr, 0, VK_SHADER_STAGE_COMPUTE_BIT, module, "main", nullptr};
        const VkComputePipelineCreateInfo cpci{VK_STRUCTURE_TYPE_COMPUTE_PIPELINE_CREATE_INFO,
                                               nullptr, 0, stage, layout, VK_NULL_HANDLE, 0};
        Vk(vkCreateComputePipelines(device, VK_NULL_HANDLE, 1, &cpci, nullptr, &pipeline));
        const VkCommandPoolCreateInfo cp{VK_STRUCTURE_TYPE_COMMAND_POOL_CREATE_INFO, nullptr,
                                         VK_COMMAND_POOL_CREATE_RESET_COMMAND_BUFFER_BIT, family};
        Vk(vkCreateCommandPool(device, &cp, nullptr, &command_pool));
        const VkCommandBufferAllocateInfo cb{VK_STRUCTURE_TYPE_COMMAND_BUFFER_ALLOCATE_INFO,
                                             nullptr, command_pool, VK_COMMAND_BUFFER_LEVEL_PRIMARY, 1};
        Vk(vkAllocateCommandBuffers(device, &cb, &command));
    }
    ~GPU() {
        vkDeviceWaitIdle(device);
        vkDestroyCommandPool(device, command_pool, nullptr);
        vkDestroyPipeline(device, pipeline, nullptr);
        vkDestroyShaderModule(device, module, nullptr);
        vkDestroyDescriptorPool(device, pool, nullptr);
        vkDestroyPipelineLayout(device, layout, nullptr);
        vkDestroyDescriptorSetLayout(device, set_layout, nullptr);
        for (const auto& buffer : buffers) {
            vkUnmapMemory(device, buffer.memory);
            vkDestroyBuffer(device, buffer.buffer, nullptr);
            vkFreeMemory(device, buffer.memory, nullptr);
        }
        vkDestroyDevice(device, nullptr);
        vkDestroyInstance(instance, nullptr);
    }
    // Runs the reducer for the packet and returns the total at its end (the carry that leaves it). The entries of
    // the snapshot (the total after each step, and the one that enters the packet) are read with Entry.
    uint64_t Run(const Packet& packet, const std::vector<uint64_t>& input) {
        REQUIRE(packet.count <= MaxSlices);
        for (const auto& report : packet.reports) REQUIRE(report.ReportOffset() <= packet.count * sizeof(uint64_t));
        std::memset(buffers[0].mapped, 0xab, 2048);
        std::memcpy(buffers[0].mapped, input.data(), input.size() * 8);
        // The entries of this packet's slot start as 0xff.. so an entry the shader did not write is visible.
        std::memset(static_cast<char*>(buffers[1].mapped) + packet.buffer * SnapshotStride, 0xff, SnapshotStride);
        std::array<VkDescriptorBufferInfo, 3> infos{{
            {buffers[0].buffer, 0, 2048},
            {buffers[1].buffer, packet.buffer * SnapshotStride, MaxReports * 8},
            {buffers[2].buffer, 0, 8},
        }};
        std::array<VkWriteDescriptorSet, 3> writes{};
        for (uint32_t i = 0; i < 3; ++i) {
            writes[i] = {VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET, nullptr, set, i, 0, 1,
                        VK_DESCRIPTOR_TYPE_STORAGE_BUFFER, nullptr, &infos[i], nullptr};
        }
        vkUpdateDescriptorSets(device, 3, writes.data(), 0, nullptr);
        Vk(vkResetCommandBuffer(command, 0));
        const VkCommandBufferBeginInfo begin{VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO,
                                             nullptr, VK_COMMAND_BUFFER_USAGE_ONE_TIME_SUBMIT_BIT, nullptr};
        Vk(vkBeginCommandBuffer(command, &begin));
        const VkMemoryBarrier before{VK_STRUCTURE_TYPE_MEMORY_BARRIER, nullptr,
            VK_ACCESS_MEMORY_WRITE_BIT | VK_ACCESS_MEMORY_READ_BIT,
            VK_ACCESS_SHADER_READ_BIT | VK_ACCESS_SHADER_WRITE_BIT};
        vkCmdPipelineBarrier(command, VK_PIPELINE_STAGE_ALL_COMMANDS_BIT,
                             VK_PIPELINE_STAGE_COMPUTE_SHADER_BIT, 0, 1, &before, 0, nullptr, 0, nullptr);
        vkCmdBindPipeline(command, VK_PIPELINE_BIND_POINT_COMPUTE, pipeline);
        vkCmdBindDescriptorSets(command, VK_PIPELINE_BIND_POINT_COMPUTE, layout, 0, 1, &set, 0, nullptr);
        // The same function the production pass is given its constants by (7.5.47).
        const ReducerParams params = MakeReducerParams(packet, packet.epoch != epoch);
        vkCmdPushConstants(command, layout, VK_SHADER_STAGE_COMPUTE_BIT, 0, sizeof(params), &params);
        vkCmdDispatch(command, 1, 1, 1);
        const VkMemoryBarrier after{VK_STRUCTURE_TYPE_MEMORY_BARRIER, nullptr,
                                    VK_ACCESS_SHADER_WRITE_BIT, VK_ACCESS_HOST_READ_BIT};
        vkCmdPipelineBarrier(command, VK_PIPELINE_STAGE_COMPUTE_SHADER_BIT,
                             VK_PIPELINE_STAGE_HOST_BIT, 0, 1, &after, 0, nullptr, 0, nullptr);
        Vk(vkEndCommandBuffer(command));
        const VkSubmitInfo submit{VK_STRUCTURE_TYPE_SUBMIT_INFO, nullptr, 0, nullptr, nullptr,
                                   1, &command, 0, nullptr};
        Vk(vkQueueSubmit(queue, 1, &submit, VK_NULL_HANDLE));
        Vk(vkQueueWaitIdle(queue));
        epoch = packet.epoch;
        return Entry(packet, packet.count);
    }
    // The entry of the snapshot at `position` steps (a report reads the one at its ReportOffset).
    uint64_t Entry(const Packet& packet, size_t position) const {
        uint64_t value;
        std::memcpy(&value, static_cast<const char*>(buffers[1].mapped) + packet.buffer * SnapshotStride +
                            position * 8, 8);
        return value;
    }
    uint64_t Snapshot(const Packet& packet) const { return Entry(packet, packet.count); }
private:
    // The snapshot of packet slot `b` (MaxReports entries, 7.5.32) lives at b * SnapshotStride of buffers[1]; the
    // production streamer has one buffer per slot. The stride is a multiple of 256 (the offset alignment of a
    // storage buffer), so the buffer grows with MaxPackets (7.5.29) and MaxReports. buffers[0] holds the 256
    // inputs of one packet (2048 bytes) and shares the size.
    static constexpr size_t SnapshotStride = (MaxReports * 8 + 255) / 256 * 256;
    static constexpr size_t BufferBytes = std::max<size_t>(2048, MaxPackets * SnapshotStride);
    void Allocate(Buffer& buffer) {
        const VkBufferCreateInfo ci{VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO, nullptr, 0, BufferBytes,
            VK_BUFFER_USAGE_STORAGE_BUFFER_BIT, VK_SHARING_MODE_EXCLUSIVE, 0, nullptr};
        Vk(vkCreateBuffer(device, &ci, nullptr, &buffer.buffer));
        VkMemoryRequirements requirements;
        vkGetBufferMemoryRequirements(device, buffer.buffer, &requirements);
        uint32_t type = 0;
        constexpr auto flags = VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT | VK_MEMORY_PROPERTY_HOST_COHERENT_BIT;
        for (; type < memory_properties.memoryTypeCount; ++type) {
            if ((requirements.memoryTypeBits & (1U << type)) &&
                (memory_properties.memoryTypes[type].propertyFlags & flags) == flags) break;
        }
        if (type == memory_properties.memoryTypeCount) throw std::runtime_error("No coherent host memory");
        const VkMemoryAllocateInfo ai{VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO, nullptr, requirements.size, type};
        Vk(vkAllocateMemory(device, &ai, nullptr, &buffer.memory));
        Vk(vkBindBufferMemory(device, buffer.buffer, buffer.memory, 0));
        Vk(vkMapMemory(device, buffer.memory, 0, VK_WHOLE_SIZE, 0, &buffer.mapped));
        std::memset(buffer.mapped, 0xff, BufferBytes);
    }
    VkInstance instance{};
    VkPhysicalDevice physical{};
    VkPhysicalDeviceMemoryProperties memory_properties{};
    VkDevice device{};
    VkQueue queue{};
    uint32_t family{};
    std::array<Buffer, 3> buffers{};
    VkDescriptorSetLayout set_layout{};
    VkPipelineLayout layout{};
    VkDescriptorPool pool{};
    VkDescriptorSet set{};
    VkShaderModule module{};
    VkPipeline pipeline{};
    VkCommandPool command_pool{};
    VkCommandBuffer command{};
    uint64_t epoch{};
};
}

TEST_CASE("Sample production GPU reducer agrees across partitions and ring reuse", "[query-segments-gpu]") {
    GPU gpu;
    uint64_t next_epoch_base = 0;
    for (const auto n : {256U, 257U, 2048U, 2049U}) {
        for (const auto partition : {1U, 7U, 256U}) {
            Ledger ledger;
            ++next_epoch_base;
            for (uint64_t i = 0; i < next_epoch_base; ++i) ledger.Reset();
            Totals cpu;
            std::map<std::tuple<size_t, uint64_t, size_t>, uint64_t> source;
            std::map<const Packet*, uint64_t> expected;
            // Report query id -> the oracle total when it was registered: the value it must read. Reports sit between
            // slices at every few positions, twice in a row sometimes, so both ends of a packet and its middle are read.
            std::map<size_t, uint64_t> expected_report;
            size_t next_query = 0, checked_reports = 0;
            uint64_t oracle = 0;
            auto seal = [&] {
                auto packet = ledger.Seal();
                expected[packet.get()] = oracle;
            };
            auto drain = [&] {
                for (const auto& p : ledger.Packets()) {
                    std::vector<uint64_t> input(p->count);
                    for (const auto& span : p->spans) {
                        for (size_t j = 0; j < span.count; ++j) {
                            input.at(span.offset + j) = source.at({span.bank, span.generation, span.first + j});
                        }
                    }
                    const auto cpu_value = cpu.Complete(*p, [&](const Span& span, size_t j) {
                        return source.at({span.bank, span.generation, span.first + j});
                    });
                    CHECK(cpu_value == expected.at(p.get()));
                    // Packets without a Reset on a report carry no zeroing: the path of before, bit for bit (7.5-D18).
                    for (const auto word : MakeReducerParams(*p, false).zero) CHECK(word == 0);
                    CHECK(gpu.Run(*p, input) == expected.at(p.get()));
                    for (const auto& report : p->reports) {
                        CHECK(report.absolute == expected_report.at(report.query));
                        CHECK(gpu.Entry(*p, report.slices) == expected_report.at(report.query));
                        ++checked_reports;
                    }
                    p->cpu_done = p->gpu_done = p->published = true;
                }
                ledger.Retire();
            };
            auto add_report = [&] {
                PrepareReport(ledger, 0, 8, [&] { ledger.Pause(); }, seal, drain);
                ledger.AddReport(next_query);
                expected_report[next_query++] = oracle;
            };
            for (size_t i = 0; i < n; ++i) {
                Prepare(ledger, [&] { ledger.Pause(); }, seal, drain);
                if (i % 29 == 0) {
                    add_report(); // before the slice: position 0 of an empty tail or the slice count of a full one
                    if (i % 2 == 0) add_report();
                }
                const uint64_t value = i % 5 == 0 ? UINT64_MAX - i : i * 17 + 3;
                ledger.Begin(9 - i / 19 % 10, i / 190, i % 19);
                source[{9 - i / 19 % 10, i / 190, i % 19}] = value;
                oracle += value;
                ledger.Pause();
                if (i % 13 == 5) add_report();
                if ((i + 1) % partition == 0) seal();
            }
            Prepare(ledger, [&] { ledger.Pause(); }, seal, drain);
            add_report();
            seal();
            drain();
            CHECK(checked_reports == next_query);
        }
    }
}

TEST_CASE("Sample GPU reports beyond the budget of one packet are sealed into the next", "[query-segments-gpu]") {
    GPU gpu;
    Ledger ledger;
    ledger.Reset(); // the first packet opens an epoch: its entry is zero
    Totals cpu;
    std::map<std::tuple<size_t, uint64_t, size_t>, uint64_t> source;
    std::map<size_t, uint64_t> expected_report;
    uint64_t oracle = 0;
    size_t checked = 0, packets = 0;
    auto seal = [&] { ledger.Seal(); ++packets; };
    auto drain = [&] {
        for (const auto& p : ledger.Packets()) {
            std::vector<uint64_t> input(p->count);
            for (const auto& span : p->spans) {
                for (size_t j = 0; j < span.count; ++j) input.at(span.offset + j) = source.at({span.bank, span.generation, span.first + j});
            }
            cpu.Complete(*p, [&](const Span& span, size_t j) { return source.at({span.bank, span.generation, span.first + j}); });
            gpu.Run(*p, input);
            for (const auto& report : p->reports) {
                CHECK(report.absolute == expected_report.at(report.query));
                CHECK(gpu.Entry(*p, report.slices) == expected_report.at(report.query));
                ++checked;
            }
            p->cpu_done = p->gpu_done = p->published = true;
        }
        ledger.Retire();
    };
    // 300 reports around a few slices: the 258th seals the first 257 (MaxReports), and no packet has more.
    size_t query = 0;
    for (size_t i = 0; i < 300; ++i) {
        if (i % 100 == 50) {
            ledger.Begin(0, 1, (i / 100) % 16);
            source[{0, 1, (i / 100) % 16}] = 1000 + i;
            oracle += 1000 + i;
            ledger.Pause();
        }
        PrepareReport(ledger, 0, 8, [&] { ledger.Pause(); }, seal, drain);
        ledger.AddReport(query);
        expected_report[query++] = oracle;
        CHECK(ledger.TailReports() <= MaxReports);
    }
    seal();
    drain();
    CHECK(packets == 2);
    CHECK(checked == query);
}

TEST_CASE("Sample GPU snapshots survive tail empty reports and delayed reset", "[query-segments-gpu]") {
    GPU gpu;
    Ledger ledger;
    ledger.Begin(1, 4, 255);
    ledger.Pause();
    auto r1 = ledger.Seal(0);
    ledger.Begin(0, 5, 0);
    ledger.Pause();
    auto tail = ledger.Seal();
    auto repeated = ledger.Seal(1);
    ledger.Reset();
    auto zero = ledger.Seal(2);
    ledger.Begin(1, 5, 0);
    ledger.Pause();
    auto current = ledger.Seal(3);
    CHECK(gpu.Run(*r1, {UINT64_MAX - 2}) == UINT64_MAX - 2);
    CHECK(gpu.Run(*tail, {7}) == 4);
    CHECK(gpu.Run(*repeated, {}) == 4);
    CHECK(gpu.Run(*zero, {}) == 0);
    CHECK(gpu.Run(*current, {5}) == 5);
    CHECK(gpu.Snapshot(*r1) == UINT64_MAX - 2);
    CHECK(gpu.Snapshot(*tail) == 4);
    CHECK(gpu.Snapshot(*repeated) == 4);
    CHECK(gpu.Snapshot(*zero) == 0);
}

// Inventory 7.5.47: the table of the five rows and the cases of 7.5-D20, the same scripts and the same hand-worked values
// that the CPU test runs (src/tests/video_core/query_segments_cases.h), through the production GLSL. Every report reads
// its own entry of the snapshot, and the carry that leaves the last packet is the one expected.
TEST_CASE("Sample GPU zeroing steps give each report its own entry in the table of 7.5.47", "[query-segments-gpu]") {
    for (const auto& scenario : QuerySegmentsCases::Scenarios()) {
        INFO(scenario.name);
        GPU gpu; // a device per script: the carry of the reducer must not come from the one before
        const auto result = QuerySegmentsCases::Execute(scenario);
        REQUIRE(result.packets.size() == scenario.packets);
        Totals cpu;
        std::map<size_t, uint64_t> from_gpu, from_cpu;
        uint64_t gpu_carry = 0, cpu_carry = 0;
        for (const auto& p : result.packets) {
            std::vector<uint64_t> input(p->count);
            for (const auto& span : p->spans) {
                for (size_t j = 0; j < span.count; ++j) {
                    input.at(span.offset + j) = result.source.at({span.bank, span.generation, span.first + j});
                }
            }
            cpu_carry = cpu.Complete(*p, [&](const Span& span, size_t j) {
                return result.source.at({span.bank, span.generation, span.first + j});
            });
            gpu_carry = gpu.Run(*p, input);
            for (const auto& report : p->reports) {
                from_cpu[report.query] = report.absolute;
                from_gpu[report.query] = gpu.Entry(*p, report.slices);
            }
        }
        CHECK(from_cpu == scenario.expected);
        CHECK(from_gpu == scenario.expected);
        CHECK(cpu_carry == scenario.carry_out);
        CHECK(gpu_carry == scenario.carry_out);
    }
}

// 7.5-D19: the zeroing mask crosses the push constants as 8 words. Zeroings at the bits that break first: the last bit of
// a word and the first of the next (31/32, 63/64) and the last step of the packet (255). Every step has a report before
// it, so the 257 entries of the snapshot are read, each against the recurrence worked out here (not by the CPU route).
TEST_CASE("Sample GPU zeroing mask bits at the word boundaries", "[query-segments-gpu]") {
    GPU gpu;
    const std::vector<size_t> zeroings{0, 31, 32, 63, 64, 100, 255};
    Ledger ledger;
    ledger.Reset();
    std::map<Key, uint64_t> source;
    std::vector<uint64_t> input(MaxSlices, 0);
    std::vector<uint64_t> entry(MaxSlices + 1, 0);
    const auto is_zeroing = [&](size_t step) { return std::find(zeroings.begin(), zeroings.end(), step) != zeroings.end(); };
    size_t query = 0, slot = 0;
    ledger.AddReport(query++); // entry 0
    for (size_t step = 0; step < MaxSlices; ++step) {
        if (is_zeroing(step)) {
            ledger.AddZeroing();
            entry[step + 1] = 0;
        } else {
            const uint64_t value = (uint64_t{1} << (step % 40)) + step; // distinct and large enough to see a lost bit
            source[{0, 1, slot}] = value;
            input.at(slot) = value; // packed input: the slots start at 0, so the slot is the sample index
            ledger.Begin(0, 1, slot++);
            ledger.Pause();
            entry[step + 1] = entry[step] + value;
        }
        ledger.AddReport(query++); // the entry after this step
    }
    REQUIRE(ledger.TailReports() == MaxReports);
    auto packet = ledger.Seal();
    REQUIRE(packet->count == MaxSlices);
    for (size_t step = 0; step < MaxSlices; ++step) CHECK(packet->IsZeroing(step) == is_zeroing(step));
    Totals cpu;
    const uint64_t cpu_end = cpu.Complete(*packet, [&](const Span& span, size_t j) { return source.at({span.bank, span.generation, span.first + j}); });
    const uint64_t gpu_end = gpu.Run(*packet, input);
    CHECK(cpu_end == entry[MaxSlices]);
    CHECK(gpu_end == entry[MaxSlices]);
    for (size_t position = 0; position <= MaxSlices; ++position) {
        CHECK(gpu.Entry(*packet, position) == entry[position]);
    }
    for (const auto& report : packet->reports) {
        CHECK(report.absolute == entry[report.slices]);
        CHECK(report.slices == report.query);
    }
}

// The zeroing at step k leaves the neighbours alone: one zeroing at each of a few positions, entries read around it.
TEST_CASE("Sample GPU a single zeroing at each word edge changes only the entries after it", "[query-segments-gpu]") {
    GPU gpu;
    size_t epochs = 0;
    for (const size_t at : {0U, 1U, 30U, 31U, 32U, 33U, 62U, 63U, 64U, 65U, 254U, 255U}) {
        Ledger ledger;
        // A new epoch for each position, so the packet enters with zero and not with the one before.
        ++epochs;
        for (size_t i = 0; i < epochs; ++i) ledger.Reset();
        std::map<Key, uint64_t> source;
        std::vector<uint64_t> input(MaxSlices, 0), entry(MaxSlices + 1, 0);
        ledger.AddReport(0);
        size_t slot = 0;
        for (size_t step = 0; step < MaxSlices; ++step) {
            if (step == at) {
                ledger.AddZeroing();
                entry[step + 1] = 0;
            } else {
                const uint64_t value = step + 1;
                source[{0, 1, slot}] = value;
                input.at(slot) = value; // packed input: the slots start at 0, so the slot is the sample index
                ledger.Begin(0, 1, slot++);
                ledger.Pause();
                entry[step + 1] = entry[step] + value;
            }
        }
        auto packet = ledger.Seal();
        const uint64_t end = gpu.Run(*packet, input);
        CHECK(end == entry[MaxSlices]);
        for (size_t position = 0; position <= MaxSlices; ++position) {
            INFO("zeroing at " << at << " entry " << position);
            CHECK(gpu.Entry(*packet, position) == entry[position]);
        }
    }
}
