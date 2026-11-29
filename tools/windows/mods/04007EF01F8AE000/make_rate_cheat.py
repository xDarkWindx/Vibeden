#!/usr/bin/env python3
# SPDX-FileCopyrightText: Copyright 2026 Vibeden contributors
# SPDX-License-Identifier: GPL-3.0-or-later
"""Writes the cheat file of the "60 FPS" mod for Fire Emblem: Fortune's Weave 1.1.0.

The mod's IPS patch makes every per-frame constant of the game come from a table at
main + 0x22B3E00, falling back to the game's own 30 FPS value while a slot is zero. This script
writes that table for one fixed rate (30 < rate <= 60) and the game's timing rate
([main + 0x21E60D8] + 0x1DC), as an Atmosphere cheat. The table layout and formulas are the ones
of the patch's origin (see README.md); only the rate is fixed here instead of measured.

Usage: python3 -I make_rate_cheat.py [rate] > "60 FPS/cheats/DB93B0125F485060.txt"
"""
import math
import struct
import sys

APP_OBJECT_POINTER = 0x21E60D8  # main-relative: pointer to the application object
RATE_OFFSET = 0x1DC             # int in that object: frames per second the game steps for
TABLE = 0x22B3E00               # main-relative: the patch's table (bss tail)


def f32(value):
    return struct.unpack('<I', struct.pack('<f', value))[0]


def bits(word):
    return struct.unpack('<f', struct.pack('<I', word))[0]


def lround(value):
    return int(math.floor(value + 0.5))


def table(rate):
    s = 30.0 / rate
    return [
        (0x04, f32(s)),
        (0x08, lround(4096.0 * s)),                       # 30 Hz step, 1/4096 units
        (0x0C, f32(bits(0x3D08AB86) * s)),                # clock fallback dt
        (0x10, f32(bits(0x3D08AB85) * s)),                # shader time per frame
        (0x14, f32(bits(0x3D088889) * s)),                # physics step
        (0x18, f32(math.pow(bits(0x3F733333), s))),       # x0.95 per frame
        (0x1C, f32(bits(0x3F4CCCCD) / s)),                # hold frames
        (0x20, f32(3.0 * s)),                             # map UI angle per frame
        (0x24, f32(1.0 - math.pow(1.0 - bits(0x3ECCCCCD), s))),  # marker glide lerp 0.4
        (0x28, f32(1.0 - math.pow(0.5, s))),              # marker height ease 0.5
        (0x2C, f32(bits(0x3DCCCCCD) * s)),                # +0.1 per frame
        (0x30, f32(bits(0x41855555) * s)),                # +16.667 ms per frame
        (0x34, f32(1.0 - math.pow(31.0 / 32.0, s))),      # marquee lerp 1/32
        (0x38, f32(bits(0xBF19999A) * s)),                # turntable acceleration
        (0x3C, f32(1.0 / (1.0 - math.pow(5.0 / 6.0, s)))),  # turntable release
        (0x40, max(1, lround(2.0 * s))),                  # physics substeps (2)
        (0x44, max(1, lround(4.0 * s))),                  # physics substeps (4)
        (0x48, f32(s - 1.0)),                             # turntable angle
        (0x4C, f32(bits(0xBC888889) * s * s)),            # unused
        (0x50, f32(s * s)),                               # cloth
        (0x00, rate),                                     # last: the table is complete
    ]


def cheat(rate):
    # Every cheat write makes the emulator take all CPU cores out of compiled code
    # (StandardVmCallbacks::MemoryWriteUnsafe), 12 times a second, so both parts write only when
    # the value in memory is not the wanted one: in steady state the cheat only reads.
    lines = [f'[{rate} FPS]']
    # The table, while its first word (written last) is not the rate.
    lines.append(f'14060000 {TABLE:08X} {rate:08X}')
    # Register E is the offset register of every table write: zero it, another cheat may not have.
    lines.append('400E0000 00000000 00000000')
    for slot, value in table(rate):
        lines.append(f'040E0000 {TABLE + slot:08X} {value & 0xFFFFFFFF:08X}')
    lines.append('20000000')
    # F = [main + pointer]; while the game has no application object yet, F is 0 and nothing is
    # written. D = rate, compared with the int at F + RATE_OFFSET.
    lines.append(f'580F0000 {APP_OBJECT_POINTER:08X}')
    lines.append('C086F400 00000000 00000000')
    lines.append(f'400D0000 00000000 {rate:08X}')
    lines.append(f'C046D2F0 {RATE_OFFSET:08X}')
    lines.append(f'780F0000 {RATE_OFFSET:08X}')
    lines.append(f'640F0000 00000000 {rate:08X}')
    lines.append('20000000')
    lines.append('20000000')
    return '\n'.join(lines) + '\n'


def main():
    rate = int(sys.argv[1]) if len(sys.argv) > 1 else 60
    if not 30 < rate <= 60:
        sys.exit('rate must be above 30 and at most 60 (the patch was made for that range)')
    sys.stdout.write(cheat(rate))


if __name__ == '__main__':
    main()
