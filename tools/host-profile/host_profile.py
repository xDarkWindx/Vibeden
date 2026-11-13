#!/usr/bin/env python3
# SPDX-FileCopyrightText: Copyright 2026 Vibeden contributors
# SPDX-License-Identifier: GPL-3.0-or-later
"""The raw device facts of a vulkaninfo profile, as a flat file the cloud tests read (docs/native-shader-gaps.md S16.33).

  python3 -I tools/host-profile/host_profile.py facts <profile.json[.xz]> [-o <file>]   facts of one profile
  python3 -I tools/host-profile/host_profile.py update                                   rewrite every committed file
  python3 -I tools/host-profile/host_profile.py check                                    committed files up to date

Input: the JSON that `vulkaninfo --json` (profile format, schema "profiles-0.8") writes for one device, plain or xz.
Output: one `key value` per line, sorted by key, after one header line `# vibeden-host-facts 1 source <path> sha256
<hex of the source file's bytes>`. A key is `<Vulkan structure>.<member>` (limits: `VkPhysicalDeviceProperties.limits.
<member>`; the first element of an array: `<member>[0]`) or `extension.<name>`. Values: `true`/`false`, decimal
integers, enumerant names (VK_DRIVER_ID_...), and flag lists as a hexadecimal mask of the Vulkan bit values. Only the
facts in FACTS are written: the ones the replica of the PipelineCache constructor and of the device code it calls
(src/tests/video_core/native_shader_captured.cpp, HostFacts) consumes. A fact the profile does not have is written as
`missing`, never guessed; an extension is a fact of the extension list, so an absent one is `false`. The tool exits
non-zero, writing nothing, on a file that is not a vulkaninfo profile, on a value of the wrong type and on a flag name
it does not know (a mask with a bit silently dropped would lie). The committed files live next to their sources,
docs/reference/host-*/host-facts.txt; `update` regenerates them and `check` fails when one differs.

The only alias accepted is the robustness2 feature structure, promoted from EXT to KHR with the same layout: the profile
of a driver that exposes only the EXT name is read under the KHR key. The device's identifiers (name, UUIDs, LUID) are
not written. Profile contents are data: this script reads them and never runs or interprets them.
"""
import argparse
import glob
import hashlib
import json
import lzma
import os
import sys

HERE = os.path.dirname(os.path.abspath(__file__))
ROOT = os.path.normpath(os.path.join(HERE, '..', '..'))
REFERENCE = os.path.join(ROOT, 'docs', 'reference')
SOURCE_NAME = 'vulkaninfo-profile.json.xz'
FACTS_NAME = 'host-facts.txt'
FORMAT = 'vibeden-host-facts 1'

# Bit values of vulkan_core.h (VK_HEADER_VERSION 345). An unknown name stops the tool.
STAGE_BITS = {
    'VK_SHADER_STAGE_VERTEX_BIT': 0x1,
    'VK_SHADER_STAGE_TESSELLATION_CONTROL_BIT': 0x2,
    'VK_SHADER_STAGE_TESSELLATION_EVALUATION_BIT': 0x4,
    'VK_SHADER_STAGE_GEOMETRY_BIT': 0x8,
    'VK_SHADER_STAGE_FRAGMENT_BIT': 0x10,
    'VK_SHADER_STAGE_COMPUTE_BIT': 0x20,
    'VK_SHADER_STAGE_TASK_BIT_EXT': 0x40,
    'VK_SHADER_STAGE_TASK_BIT_NV': 0x40,
    'VK_SHADER_STAGE_MESH_BIT_EXT': 0x80,
    'VK_SHADER_STAGE_MESH_BIT_NV': 0x80,
    'VK_SHADER_STAGE_RAYGEN_BIT_KHR': 0x100,
    'VK_SHADER_STAGE_ANY_HIT_BIT_KHR': 0x200,
    'VK_SHADER_STAGE_CLOSEST_HIT_BIT_KHR': 0x400,
    'VK_SHADER_STAGE_MISS_BIT_KHR': 0x800,
    'VK_SHADER_STAGE_INTERSECTION_BIT_KHR': 0x1000,
    'VK_SHADER_STAGE_CALLABLE_BIT_KHR': 0x2000,
    'VK_SHADER_STAGE_SUBPASS_SHADING_BIT_HUAWEI': 0x4000,
    'VK_SHADER_STAGE_CLUSTER_CULLING_BIT_HUAWEI': 0x80000,
}
SUBGROUP_BITS = {
    'VK_SUBGROUP_FEATURE_BASIC_BIT': 0x1,
    'VK_SUBGROUP_FEATURE_VOTE_BIT': 0x2,
    'VK_SUBGROUP_FEATURE_ARITHMETIC_BIT': 0x4,
    'VK_SUBGROUP_FEATURE_BALLOT_BIT': 0x8,
    'VK_SUBGROUP_FEATURE_SHUFFLE_BIT': 0x10,
    'VK_SUBGROUP_FEATURE_SHUFFLE_RELATIVE_BIT': 0x20,
    'VK_SUBGROUP_FEATURE_CLUSTERED_BIT': 0x40,
    'VK_SUBGROUP_FEATURE_QUAD_BIT': 0x80,
    'VK_SUBGROUP_FEATURE_PARTITIONED_BIT_EXT': 0x100,
    'VK_SUBGROUP_FEATURE_PARTITIONED_BIT_NV': 0x100,
    'VK_SUBGROUP_FEATURE_ROTATE_BIT': 0x200,
    'VK_SUBGROUP_FEATURE_ROTATE_BIT_KHR': 0x200,
    'VK_SUBGROUP_FEATURE_ROTATE_CLUSTERED_BIT': 0x400,
    'VK_SUBGROUP_FEATURE_ROTATE_CLUSTERED_BIT_KHR': 0x400,
}
ALIASES = {'VkPhysicalDeviceRobustness2FeaturesKHR': ('VkPhysicalDeviceRobustness2FeaturesEXT',)}

PROPS = 'VkPhysicalDeviceProperties'
LIMITS = PROPS + '.limits'
V11F, V12F, V13F = ('VkPhysicalDeviceVulkan11Features', 'VkPhysicalDeviceVulkan12Features',
                    'VkPhysicalDeviceVulkan13Features')
V11P, V12P, V13P = ('VkPhysicalDeviceVulkan11Properties', 'VkPhysicalDeviceVulkan12Properties',
                    'VkPhysicalDeviceVulkan13Properties')
MESHP = 'VkPhysicalDeviceMeshShaderPropertiesEXT'

# (key, kind). Kinds: bool, uint, enum, stages, subgroup. Keep in step with HostFacts in native_shader_captured.cpp.
FACTS = [
    (PROPS + '.apiVersion', 'uint'),
    (PROPS + '.driverVersion', 'uint'),
    (PROPS + '.vendorID', 'uint'),
    *[(LIMITS + '.' + name, 'uint') for name in (
        'minStorageBufferOffsetAlignment', 'maxClipDistances', 'maxPerStageDescriptorSampledImages',
        'maxPerStageResources', 'maxDescriptorSetSamplers', 'maxDescriptorSetUniformBuffers',
        'maxDescriptorSetUniformBuffersDynamic', 'maxDescriptorSetStorageBuffers',
        'maxDescriptorSetStorageBuffersDynamic', 'maxDescriptorSetSampledImages', 'maxDescriptorSetStorageImages',
        'maxDescriptorSetInputAttachments')],
    *[('VkPhysicalDeviceFeatures.' + name, 'bool') for name in (
        'shaderInt16', 'shaderInt64', 'shaderFloat64', 'shaderStorageImageReadWithoutFormat', 'multiViewport')],
    *[(V11F + '.' + name, 'bool') for name in ('storageBuffer16BitAccess', 'uniformAndStorageBuffer16BitAccess')],
    *[(V12F + '.' + name, 'bool') for name in (
        'shaderInt8', 'shaderFloat16', 'storageBuffer8BitAccess', 'uniformAndStorageBuffer8BitAccess',
        'shaderBufferInt64Atomics', 'shaderSharedInt64Atomics', 'shaderSampledImageArrayNonUniformIndexing',
        'shaderStorageImageArrayNonUniformIndexing', 'shaderUniformTexelBufferArrayNonUniformIndexing',
        'shaderStorageTexelBufferArrayNonUniformIndexing')],
    *[(V13F + '.' + name, 'bool') for name in ('subgroupSizeControl', 'shaderDemoteToHelperInvocation')],
    (V11P + '.subgroupSize', 'uint'),
    (V11P + '.subgroupSupportedStages', 'stages'),
    (V11P + '.subgroupSupportedOperations', 'subgroup'),
    (V12P + '.driverID', 'enum'),
    (V12P + '.denormBehaviorIndependence', 'enum'),
    (V12P + '.roundingModeIndependence', 'enum'),
    *[(V12P + '.' + name, 'bool') for name in (
        'shaderDenormPreserveFloat16', 'shaderDenormPreserveFloat32', 'shaderDenormFlushToZeroFloat16',
        'shaderDenormFlushToZeroFloat32', 'shaderSignedZeroInfNanPreserveFloat16',
        'shaderSignedZeroInfNanPreserveFloat32', 'shaderSignedZeroInfNanPreserveFloat64')],
    (V13P + '.minSubgroupSize', 'uint'),
    (V13P + '.maxSubgroupSize', 'uint'),
    (V13P + '.requiredSubgroupSizeStages', 'stages'),
    *[('VkPhysicalDeviceWorkgroupMemoryExplicitLayoutFeaturesKHR.' + name, 'bool') for name in (
        'workgroupMemoryExplicitLayout', 'workgroupMemoryExplicitLayoutScalarBlockLayout',
        'workgroupMemoryExplicitLayout8BitAccess', 'workgroupMemoryExplicitLayout16BitAccess')],
    ('VkPhysicalDeviceShaderQuadControlFeaturesKHR.shaderQuadControl', 'bool'),
    ('VkPhysicalDeviceDepthClipControlFeaturesEXT.depthClipControl', 'bool'),
    ('VkPhysicalDeviceTransformFeedbackFeaturesEXT.transformFeedback', 'bool'),
    ('VkPhysicalDeviceTransformFeedbackFeaturesEXT.geometryStreams', 'bool'),
    ('VkPhysicalDeviceTransformFeedbackPropertiesEXT.maxTransformFeedbackBuffers', 'uint'),
    ('VkPhysicalDeviceRobustness2FeaturesKHR.nullDescriptor', 'bool'),
    ('VkPhysicalDeviceFragmentShadingRatePropertiesKHR.primitiveFragmentShadingRateWithMultipleViewports', 'bool'),
    ('VkPhysicalDeviceMeshShaderFeaturesEXT.taskShader', 'bool'),
    ('VkPhysicalDeviceMeshShaderFeaturesEXT.meshShader', 'bool'),
    *[(MESHP + '.' + name, 'uint') for name in (
        'maxTaskWorkGroupSize[0]', 'maxMeshWorkGroupSize[0]', 'maxTaskPayloadSize', 'maxTaskSharedMemorySize',
        'maxMeshSharedMemorySize', 'maxMeshOutputVertices', 'maxMeshOutputPrimitives', 'maxTaskWorkGroupCount[0]',
        'maxMeshWorkGroupCount[0]', 'maxTaskPayloadAndSharedMemorySize', 'maxMeshPayloadAndSharedMemorySize',
        'maxMeshOutputMemorySize', 'maxMeshPayloadAndOutputMemorySize', 'meshOutputPerVertexGranularity',
        'meshOutputPerPrimitiveGranularity')],
    *[('extension.' + name, 'extension') for name in (
        'VK_KHR_spirv_1_4', 'VK_KHR_shader_float_controls', 'VK_EXT_shader_viewport_index_layer',
        'VK_NV_viewport_array2', 'VK_NV_geometry_shader_passthrough', 'VK_KHR_workgroup_memory_explicit_layout',
        'VK_KHR_shader_quad_control', 'VK_EXT_depth_clip_control', 'VK_EXT_transform_feedback', 'VK_EXT_robustness2',
        'VK_EXT_mesh_shader', 'VK_KHR_fragment_shading_rate')],
]


class NotAProfile(Exception):
    pass


def load(path):
    """(bytes, device capabilities) of a vulkaninfo profile; NotAProfile when it is something else."""
    with open(path, 'rb') as file:
        raw = file.read()
    try:
        text = lzma.decompress(raw) if raw[:6] == b'\xfd7zXZ\x00' else raw
        document = json.loads(text)
    except (lzma.LZMAError, ValueError) as error:
        raise NotAProfile(f'{path}: not JSON ({error})')
    if not isinstance(document, dict) or 'profiles' not in str(document.get('$schema', '')):
        raise NotAProfile(f'{path}: no vulkan profiles $schema')
    try:
        device = document['capabilities']['device']
        for part in ('properties', 'features', 'extensions'):
            if not isinstance(device[part], dict):
                raise KeyError(part)
        if not isinstance(device['properties'][PROPS], dict):
            raise KeyError(PROPS)
    except (KeyError, TypeError) as error:
        raise NotAProfile(f'{path}: no capabilities.device {error}')
    return raw, device


def lookup(device, key):
    """The JSON value of a key, or None when the profile does not have it."""
    struct, _, member = key.partition('.')
    index = None
    if member.endswith('[0]'):
        member, index = member[:-3], 0
    for name in (struct, *ALIASES.get(struct, ())):
        for part in ('properties', 'features'):
            value = device[part].get(name)
            if value is None:
                continue
            for step in member.split('.'):
                if not isinstance(value, dict) or step not in value:
                    value = None
                    break
                value = value[step]
            if value is not None and index is not None:
                if not isinstance(value, list) or not value:
                    raise NotAProfile(f'{key}: not an array')
                value = value[index]
            if value is not None:
                return value
    return None


def render(key, kind, value):
    if kind == 'bool':
        if not isinstance(value, bool):
            raise NotAProfile(f'{key}: {value!r} is not a boolean')
        return 'true' if value else 'false'
    if kind == 'uint':
        if isinstance(value, bool) or not isinstance(value, int) or value < 0:
            raise NotAProfile(f'{key}: {value!r} is not an unsigned integer')
        return str(value)
    if kind == 'enum':
        if not isinstance(value, str) or not value.startswith('VK_') or ' ' in value:
            raise NotAProfile(f'{key}: {value!r} is not an enumerant')
        return value
    table = STAGE_BITS if kind == 'stages' else SUBGROUP_BITS
    if not isinstance(value, list):
        raise NotAProfile(f'{key}: {value!r} is not a flag list')
    mask = 0
    for name in value:
        if name not in table:
            raise NotAProfile(f'{key}: unknown flag {name!r}')
        mask |= table[name]
    return f'{mask:#x}'


def facts(path):
    raw, device = load(path)
    lines = []
    for key, kind in FACTS:
        if kind == 'extension':
            lines.append(f'{key} {"true" if key[len("extension."):] in device["extensions"] else "false"}')
            continue
        value = lookup(device, key)
        lines.append(f'{key} {"missing" if value is None else render(key, kind, value)}')
    source = os.path.relpath(os.path.abspath(path), ROOT)
    if source.startswith('..'):
        source = os.path.basename(path)
    header = f'# {FORMAT} source {source} sha256 {hashlib.sha256(raw).hexdigest()}'
    return '\n'.join([header, *sorted(lines)]) + '\n'


def committed():
    return sorted(glob.glob(os.path.join(REFERENCE, 'host-*', SOURCE_NAME)))


def command_facts(args):
    text = facts(args.profile)
    if args.output:
        with open(args.output, 'w', encoding='utf-8', newline='\n') as file:
            file.write(text)
    else:
        sys.stdout.write(text)
    return 0


def command_update(_):
    sources = committed()
    texts = [(os.path.join(os.path.dirname(path), FACTS_NAME), facts(path)) for path in sources]
    for target, text in texts:
        with open(target, 'w', encoding='utf-8', newline='\n') as file:
            file.write(text)
        print(f'wrote {os.path.relpath(target, ROOT)}')
    return 0 if sources else 1


def command_check(_):
    sources = committed()
    problems = 0
    for path in sources:
        target = os.path.join(os.path.dirname(path), FACTS_NAME)
        expected = facts(path)
        try:
            with open(target, encoding='utf-8') as file:
                actual = file.read()
        except FileNotFoundError:
            actual = None
        if actual != expected:
            problems += 1
            print(f'PROBLEM {os.path.relpath(target, ROOT)}: '
                  f'{"missing" if actual is None else "out of date"} (run update)')
    print(f'{len(sources)} profile(s), {problems} problem(s)')
    return 1 if problems or not sources else 0


def main():
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    commands = parser.add_subparsers(dest='command', required=True)
    one = commands.add_parser('facts')
    one.add_argument('profile')
    one.add_argument('-o', '--output')
    one.set_defaults(run=command_facts)
    commands.add_parser('update').set_defaults(run=command_update)
    commands.add_parser('check').set_defaults(run=command_check)
    args = parser.parse_args()
    try:
        return args.run(args)
    except NotAProfile as error:
        print(f'error: {error}', file=sys.stderr)
        return 2


if __name__ == '__main__':
    sys.exit(main())
