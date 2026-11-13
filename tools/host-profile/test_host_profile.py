#!/usr/bin/env python3
# SPDX-FileCopyrightText: Copyright 2026 Vibeden contributors
# SPDX-License-Identifier: GPL-3.0-or-later
"""Tests of host_profile.py on synthetic profiles (python3 -I tools/host-profile/test_host_profile.py; exit 0 and "ok").

What they hold: every fact of FACTS is written once, sorted, after a header with the source's sha256; a fact the profile
does not have is `missing` and an absent extension is `false`; flag lists become the mask of their Vulkan bits; the
robustness2 EXT name is read under the KHR key; xz and plain JSON give the same facts; a file that is not a vulkaninfo
profile, a value of the wrong type and an unknown flag are refused (exit 2, nothing written); `check` fails on a
committed file that differs. Docs: docs/native-shader-gaps.md S16.33.
"""
import contextlib
import hashlib
import importlib.util
import io
import json
import lzma
import os
import sys
import tempfile

HERE = os.path.dirname(os.path.abspath(__file__))
spec = importlib.util.spec_from_file_location('host_profile', os.path.join(HERE, 'host_profile.py'))
tool = importlib.util.module_from_spec(spec)
spec.loader.exec_module(tool)


def profile():
    return {
        '$schema': 'https://schema.khronos.org/vulkan/profiles-0.8-latest.json',
        'capabilities': {'device': {
            'extensions': {'VK_KHR_spirv_1_4': 1, 'VK_EXT_robustness2': 1},
            'features': {
                'VkPhysicalDeviceFeatures': {'shaderInt16': True, 'shaderInt64': False},
                'VkPhysicalDeviceRobustness2FeaturesEXT': {'nullDescriptor': True},
            },
            'properties': {
                'VkPhysicalDeviceProperties': {'apiVersion': 4211029, 'limits': {'maxClipDistances': 8}},
                'VkPhysicalDeviceVulkan11Properties': {
                    'subgroupSize': 32,
                    'subgroupSupportedStages': ['VK_SHADER_STAGE_COMPUTE_BIT', 'VK_SHADER_STAGE_MESH_BIT_EXT'],
                    'subgroupSupportedOperations': ['VK_SUBGROUP_FEATURE_VOTE_BIT', 'VK_SUBGROUP_FEATURE_QUAD_BIT'],
                },
                'VkPhysicalDeviceVulkan12Properties': {'driverID': 'VK_DRIVER_ID_AMD_PROPRIETARY'},
                'VkPhysicalDeviceMeshShaderPropertiesEXT': {'maxMeshWorkGroupSize': [128, 1, 1]},
            },
        }},
    }


def write(directory, name, document, compress=False):
    path = os.path.join(directory, name)
    data = json.dumps(document).encode()
    with open(path, 'wb') as file:
        file.write(lzma.compress(data) if compress else data)
    return path


def parse(text):
    lines = text.splitlines()
    return lines[0], dict(line.split(' ', 1) for line in lines[1:])


def refused(path):
    stderr = io.StringIO()
    argv = sys.argv
    sys.argv = ['host_profile.py', 'facts', path]
    try:
        with contextlib.redirect_stderr(stderr), contextlib.redirect_stdout(io.StringIO()) as out:
            code = tool.main()
    finally:
        sys.argv = argv
    return code == 2 and out.getvalue() == '' and 'error:' in stderr.getvalue()


def main():
    with tempfile.TemporaryDirectory() as directory:
        path = write(directory, 'p.json', profile())
        text = tool.facts(path)
        header, facts = parse(text)
        with open(path, 'rb') as file:
            assert header.endswith('sha256 ' + hashlib.sha256(file.read()).hexdigest()), header
        assert header.startswith('# vibeden-host-facts 1 source p.json '), header
        keys = [line.split(' ', 1)[0] for line in text.splitlines()[1:]]
        assert keys == sorted(keys) and len(keys) == len(tool.FACTS) == len(set(keys)), 'one sorted line per fact'
        assert facts['VkPhysicalDeviceFeatures.shaderInt16'] == 'true'
        assert facts['VkPhysicalDeviceFeatures.shaderInt64'] == 'false'
        assert facts['VkPhysicalDeviceFeatures.shaderFloat64'] == 'missing', 'absent member is missing'
        assert facts['VkPhysicalDeviceVulkan13Properties.maxSubgroupSize'] == 'missing', 'absent struct is missing'
        assert facts['VkPhysicalDeviceProperties.limits.maxClipDistances'] == '8'
        assert facts['VkPhysicalDeviceProperties.limits.maxPerStageResources'] == 'missing'
        assert facts['VkPhysicalDeviceVulkan11Properties.subgroupSupportedStages'] == '0xa0'
        assert facts['VkPhysicalDeviceVulkan11Properties.subgroupSupportedOperations'] == '0x82'
        assert facts['VkPhysicalDeviceVulkan12Properties.driverID'] == 'VK_DRIVER_ID_AMD_PROPRIETARY'
        assert facts['VkPhysicalDeviceMeshShaderPropertiesEXT.maxMeshWorkGroupSize[0]'] == '128'
        assert facts['VkPhysicalDeviceRobustness2FeaturesKHR.nullDescriptor'] == 'true', 'EXT alias'
        assert facts['extension.VK_KHR_spirv_1_4'] == 'true'
        assert facts['extension.VK_EXT_mesh_shader'] == 'false', 'absent extension is false, not missing'
        packed = write(directory, 'p.json.xz', profile(), compress=True)
        assert parse(tool.facts(packed))[1] == facts, 'xz and plain read alike'

        # Refusals: not a profile, wrong types, unknown flags, broken arrays.
        assert refused(write(directory, 'list.json', [1, 2]))
        assert refused(write(directory, 'schema.json', {**profile(), '$schema': 'other'}))
        with open(os.path.join(directory, 'text.json'), 'w') as file:
            file.write('not json')
        assert refused(os.path.join(directory, 'text.json'))
        no_device = profile()
        del no_device['capabilities']['device']['properties']['VkPhysicalDeviceProperties']
        assert refused(write(directory, 'nodevice.json', no_device))
        for struct, member, value in (
                ('VkPhysicalDeviceFeatures', 'shaderInt16', 1),
                ('VkPhysicalDeviceVulkan11Properties', 'subgroupSize', True),
                ('VkPhysicalDeviceVulkan11Properties', 'subgroupSize', -1),
                ('VkPhysicalDeviceVulkan12Properties', 'driverID', 4),
                ('VkPhysicalDeviceVulkan11Properties', 'subgroupSupportedStages', ['VK_SHADER_STAGE_UNKNOWN_BIT']),
                ('VkPhysicalDeviceVulkan11Properties', 'subgroupSupportedOperations', 'VK_SUBGROUP_FEATURE_VOTE_BIT'),
                ('VkPhysicalDeviceMeshShaderPropertiesEXT', 'maxMeshWorkGroupSize', [])):
            bad = profile()
            device = bad['capabilities']['device']
            part = 'features' if 'Features' in struct and 'Properties' not in struct else 'properties'
            device[part][struct][member] = value
            assert refused(write(directory, 'bad.json', bad)), (struct, member, value)

        # check: a committed file that differs from its source is a problem.
        reference = os.path.join(directory, 'reference', 'host-x')
        os.makedirs(reference)
        source = write(reference, tool.SOURCE_NAME, profile(), compress=True)
        tool.REFERENCE = os.path.join(directory, 'reference')
        with contextlib.redirect_stdout(io.StringIO()):
            assert tool.command_check(None) == 1, 'missing file'
            assert tool.command_update(None) == 0
            assert tool.command_check(None) == 0
            target = os.path.join(reference, tool.FACTS_NAME)
            with open(target, 'a') as file:
                file.write('extra 1\n')
            assert tool.command_check(None) == 1, 'stale file'
        assert os.path.exists(source)
    print('ok')
    return 0


if __name__ == '__main__':
    sys.exit(main())
