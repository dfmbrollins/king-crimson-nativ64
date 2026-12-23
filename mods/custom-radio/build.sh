#!/usr/bin/env bash
# Builds libcustom-radio.so, a VISE plugin for Nativ64 on Linux, into out/.
#   ./build.sh       VISE_ROOT names a VISE v0.8.0 source folder (default: the one Nativ64's own build fetched)
set -euo pipefail
here=$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)
UP=$here/upstream
VISE=${VISE_ROOT:-$HOME/.cache/nativ64/mod-sources/build/vise-v0.8.0-src}
[[ -f $VISE/sdk/include/vise.h ]] || { echo "VISE SDK not found at $VISE (set VISE_ROOT)" >&2; exit 1; }
python3 -I "$here/port.py" "$UP"
mkdir -p "$here/out/obj"
# No folder names of the building machine in the plugin.
maps=(-ffile-prefix-map="$here"=custom-radio -ffile-prefix-map="$VISE"=vise)
CXXFLAGS=(-std=c++20 -O2 -fPIC -fvisibility=hidden "${maps[@]}" -Wall -Wextra -Wno-unused-parameter -Wno-unused-function
    -Wno-unused-variable -Wno-missing-field-initializers
    -I"$here/shim" -I"$here/src" -I"$here/gen" -I"$VISE/sdk/include" -I"$VISE/core/include" -I"$UP/third_party" -I"$here/third_party")
objs=()
pids=()
for f in main player port logo wheel pictures audio_api; do
    o="$here/out/obj/$f.o"
    c++ "${CXXFLAGS[@]}" -c "$here/src/$f.cpp" -o "$o" & pids+=($!)
    objs+=("$o")
done
# The audio module once per station, each copy in a namespace of its own.
for k in 0 1 2 3 4 5; do
    o="$here/out/obj/game_audio_$k.o"
    c++ "${CXXFLAGS[@]}" -Dfm=fm_s$k -c "$here/gen/game_audio.cpp" -o "$o" & pids+=($!)
    objs+=("$o")
done
cc -O2 -fPIC -fvisibility=hidden "${maps[@]}" -w -I"$UP/third_party" -c "$here/src/decoders.c" -o "$here/out/obj/decoders.o" & pids+=($!)
objs+=("$here/out/obj/decoders.o")
for p in "${pids[@]}"; do wait "$p"; done
c++ -shared -s -o "$here/out/libcustom-radio.so" "${objs[@]}" -Wl,--no-undefined -Wl,-z,defs -pthread -static-libstdc++ -static-libgcc -Wl,--exclude-libs,ALL -Wl,-Bsymbolic
echo "built $here/out/libcustom-radio.so"
