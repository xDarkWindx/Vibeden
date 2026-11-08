#!/bin/sh
# SPDX-License-Identifier: GPL-3.0-or-later
# O1c mutations, made on a COPY of nx2_sysmix_ring.h in a scratch directory (the shipped header is never touched). A sed that
# changes nothing stops the script. Each mutant must make at least one case fail; the control (no mutation) must fail none.
set -eu
root=$(CDPATH= cd -- "$(dirname -- "$0")/../.." && pwd)
out=${NX2_AUDIO_OUT:-/tmp/nx2-audio-mutants}
rel=core/hle/service/audio/nx2_sysmix_ring.h
mkdir -p "$out"
mutations='
filled-no-modulo|s/return (write + capacity - read) % capacity;/return write - read;/
free-off-by-one|s/return capacity - 1 - filled;/return capacity - filled;/
indices-allow-capacity|s/write < capacity \&\& read < capacity/write <= capacity \&\& read <= capacity/
split-never-wraps|s/std::min(count, capacity - read)/count/
buffer-wrap-unchecked|s/ \&\& buffer + size >= buffer//
buffer-size-unchecked|s/size >= MinBufferSize/size > 0/
buffer-align-unchecked|s/ \&\& (buffer % 4) == 0//
open-forgets-empty-slot|s/u64{Capacity(frames)} \* channels/u64{frames} * channels/
open-frames-unbounded|s/frames > MaxFrames || //
open-channels-unbounded|s/ || channels > MaxChannels//
data-offset-flag-ignored|s/(open_flags \& 1)/(open_flags \& 2)/
owed-drops-fraction|s/accumulator -= owed;/accumulator = 0;/
float-scale|s/\* 32768.0f;/* 32767.0f;/
float-nonfinite-kept|s/std::isfinite(value)/true/
mono-not-duplicated|s/(channels == 1 ? 0 : channel)/channel/
output-sample-rate-any|s/ \&\& sample_rate == 48000//
props-zero-channels|s/put32(0x108, DeviceChannels);/put32(0x108, 0);/
props-zero-device-id|s/put32(0x220, DeviceId);/put32(0x220, 0);/
props-not-cleared|s/    block.fill(0);//
name-unterminated|s/std::min(requested_name.size(), NameSize - 1)/std::min(requested_name.size(), NameSize)/
'
build() { # dir
    ${CXX:-g++} -std=c++20 -O2 -I "$1" -I "$root/src" "$root/src/tests/core/nx2_sysmix_ring.cpp" -lCatch2Main -lCatch2 -o "$1/t" 2>"$1/err" || return 1
}
run_one() { # dir name
    rm -rf "$out/$2"; mkdir -p "$out/$2/core/hle/service/audio"
    cp "$root/src/$rel" "$out/$2/$rel"
    if [ -n "${3:-}" ]; then
        sed -i "$3" "$out/$2/$rel"
        if cmp -s "$root/src/$rel" "$out/$2/$rel"; then echo "FAIL: mutation $2 changed nothing" >&2; exit 1; fi
    fi
    if ! build "$out/$2"; then echo "$2: does not compile (not counted)"; head -3 "$out/$2/err"; return 2; fi
    failed=$("$out/$2/t" --list-tests --verbosity quiet | grep '^nx2 sysmix' | while IFS= read -r c; do
        spec=$(printf '%s' "$c" | sed 's/,/\\,/g')
        "$out/$2/t" "$spec" >/dev/null 2>&1 || printf '%s\n' "$c"
    done)
    n=$(printf '%s' "$failed" | grep -c . || true)
    echo "$2: $n case(s) fail"
    printf '%s\n' "$failed" | sed 's/^/    /' | head -3
    return 0
}
echo "== control"
ctl=$(run_one control control | head -1)
echo "$ctl"
case "$ctl" in "control: 0 case(s) fail") ;; *) echo "FAIL: control" >&2; exit 1;; esac
bad=0
for m in $(printf '%s' "$mutations" | grep . | cut -d'|' -f1); do
    expr=$(printf '%s\n' "$mutations" | grep "^$m|" | cut -d'|' -f2-)
    res=$(run_one x "$m" "$expr" || true)
    printf '%s\n' "$res" | head -4
    case "$res" in *": 0 case(s) fail"*|*"does not compile"*) bad=$((bad + 1));; esac
done
[ "$bad" -eq 0 ] || { echo "FAIL: $bad mutant(s) not killed" >&2; exit 1; }
echo "nx2-audio mutants: all killed, control clean"
