#!/usr/bin/env python3
# SPDX-FileCopyrightText: Copyright 2026 Vibeden contributors
# SPDX-License-Identifier: GPL-3.0-or-later
"""Writes a copy of Maxwell::TranslateProgram that stops right before TexturePass (TranslateUpToTexture), so the probe
can read the IR the pass receives. The anonymous-namespace helpers of translate_program.cpp are not reachable otherwise."""
import sys
src = open(sys.argv[1]).read()
a = src.index('IR::Program TranslateProgram(ObjectPool<IR::Inst>& inst_pool')
b = src.index('Optimization::TexturePass(env, program, normalized_host_info);')
body = src[a:b].replace('IR::Program TranslateProgram(', 'IR::Program TranslateUpToTextureImpl(', 1) + '    return program;\n}\n}\n'
tail = ('\nShader::IR::Program TranslateUpToTexture(Shader::ObjectPool<Shader::IR::Inst>& a, Shader::ObjectPool<Shader::IR::Block>& b,'
        ' Shader::Environment& e, Shader::Maxwell::Flow::CFG& c, const Shader::HostTranslateInfo& h) {'
        ' return Shader::Maxwell::TranslateUpToTextureImpl(a, b, e, c, h); }\n')
open(sys.argv[2], 'w').write(src[:a] + body + tail)
