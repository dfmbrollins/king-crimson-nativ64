#!/usr/bin/env bash
# King Crimson: assembles the release folder from the game program built from this branch, an unpacked nativ64 for
# Linux release of the same version (its bundled libraries, larp's replacement shaders and the licences) and the
# mixed shader pack (colour geometry translated, everything else the pack, Fix 1). Optionally copies in a warm
# pipeline store and NVIDIA shader cache (for a local install only: never ship them).
#
#   packaging/king-crimson/assemble.sh DEST MIXED_PACK NATIV64_RELEASE_DIR [PIPELINE_STORE] [NVIDIA_GLCACHE]
set -euo pipefail
ROOT=$(cd -- "$(dirname -- "${BASH_SOURCE[0]}")/../.." && pwd -P)
KC="$ROOT/packaging/king-crimson"
BIN=${KC_BIN:-$ROOT/build/cargo/kc/release/nativ64-run} # built against build/kc-vkx-native (VKX_NATIVE_LIB_DIR)
DEST=${1:?usage: assemble.sh DEST MIXED_PACK NATIV64_RELEASE_DIR [PIPELINE_STORE] [NVIDIA_GLCACHE]}
PACK=${2:?the mixed shader pack folder}
UP=${3:?an unpacked nativ64-linux release of the merged version (e.g. nativ64-linux-1.6.1-x86_64)}
STORE=${4:-}
GLCACHE=${5:-}
[[ -x $BIN ]] || { echo "no game program at $BIN: build it first" >&2; exit 1; }
[[ -d $PACK ]] || { echo "no shader pack at $PACK" >&2; exit 1; }
[[ -f $UP/run.sh && -d $UP/lib/vkd3d ]] || { echo "$UP is not an unpacked nativ64 release" >&2; exit 1; }
[[ ! -e $DEST ]] || { echo "$DEST exists: remove it first" >&2; exit 1; }
mkdir -p "$DEST"/{bin,lib/king-crimson,app/target,scripts}
install -m 755 "$BIN" "$DEST/bin/King Crimson"
# The runner's RPATH names the stage's depth ($ORIGIN/../../../../lib/vkd3d/...); bin/ is one folder down. The new path
# is shorter: rewritten in place in .dynstr, NUL-padded (no patchelf needed).
python3 -I - "$DEST/bin/King Crimson" <<'PY'
import sys
p = sys.argv[1]
b = bytearray(open(p, "rb").read())
old, new = b"$ORIGIN/../../../../lib/vkd3d/prefix-diag2/lib\0", b"$ORIGIN/../lib/vkd3d/prefix-diag2/lib\0"
assert b.count(old) == 1, "RPATH not found exactly once"
i = b.index(old)
b[i:i + len(old)] = new + b"\0" * (len(old) - len(new))
open(p, "wb").write(bytes(b))
PY
for d in dlss dxc dxil-spirv fsr4 vkd3d deps provider-deps; do [[ ! -d $UP/lib/$d ]] || cp -a "$UP/lib/$d" "$DEST/lib/$d"; done
cp -r --reflink=auto "$PACK" "$DEST/lib/vkx-shaders"
cp "$KC/lib/storefree.txt" "$KC/lib/nobufwrite.txt" "$DEST/lib/king-crimson/"
mkdir -p "$DEST/app/launcher"
cp -R "$ROOT/nativ64/launcher/nativ64_launcher" "$DEST/app/launcher/"
install -m 755 "$ROOT/nativ64/launcher/king-crimson-launcher" "$DEST/app/launcher/"
find "$DEST/app" -name __pycache__ -type d -prune -exec rm -rf {} +
cp -a "$UP/nativ64/target/shader-replace" "$DEST/app/target/shader-replace"
sed 's|host=${NATIV64_RUN:-$here/nativ64/target/larp/release/nativ64-run}|host=${NATIV64_RUN:-$here/bin/King Crimson}|; s|no nativ64-run at|no game program at|' \
    "$ROOT/scripts/run-title.sh" > "$DEST/scripts/run-title.sh"
chmod 755 "$DEST/scripts/run-title.sh"
install -m 755 "$KC/King Crimson" "$DEST/King Crimson"
cp "$KC/README.txt" "$DEST/README.txt"
cp "$UP/LICENSE" "$UP/LICENSES.md" "$DEST/"
cp -a "$UP/licenses" "$DEST/licenses"
[[ -z $STORE ]] || { mkdir -p "$DEST/state"; cp -r --reflink=auto "$STORE" "$DEST/state/vkx-pipelines"; }
[[ -z $GLCACHE ]] || { mkdir -p "$DEST/state/larp-cache"; cp -r --reflink=auto "$GLCACHE" "$DEST/state/larp-cache/nvidia-glcache"; }
# "King Crimson" writes King Crimson.desktop beside itself on first start, with the folder's real path.
echo "assembled $DEST"
