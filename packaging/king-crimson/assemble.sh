#!/usr/bin/env bash
# King Crimson: makes the release from the official Nativ64 for Linux package of the version this tree is based on
# (its programs and libraries, unchanged), this tree's launcher and the King Crimson shader pack.
#
#   packaging/king-crimson/assemble.sh NATIV64_TARBALL SHADER_PACK OUT_DIR
#
# NATIV64_TARBALL is nativ64-linux-<version>-x86_64.tar.zst with its .sha256 beside it. The result is
# OUT_DIR/king-crimson-<version>-x86_64.tar.zst and its .sha256.
set -euo pipefail
ROOT=$(cd -- "$(dirname -- "${BASH_SOURCE[0]}")/../.." && pwd -P)
UP=$(realpath -e -- "${1:?usage: assemble.sh NATIV64_TARBALL SHADER_PACK OUT_DIR}")
PACK=$(realpath -e -- "${2:?the shader pack folder}")
OUT=$(realpath -m -- "${3:?the output folder}")
die() { printf 'assemble.sh: %s\n' "$*" >&2; exit 1; }
base=$(tr -d '[:space:]' <"$ROOT/VERSION")
version=$(sed -n 's/^__version__ = "\([^"]*\)".*/\1/p' "$ROOT/nativ64/launcher/nativ64_launcher/__init__.py")
name="king-crimson-$version-x86_64"
[[ $(basename -- "$UP") == "nativ64-linux-$base-x86_64.tar.zst" ]] || die "this tree is based on Nativ64 $base, not $(basename -- "$UP")"
(cd "$(dirname -- "$UP")" && sha256sum --quiet -c "$(basename -- "$UP").sha256") || die "the Nativ64 package's checksum does not match"
[[ -f $PACK/cb681e696149cec6.spv ]] || die "$PACK is not the King Crimson shader pack"
[[ ! -e $OUT/$name && ! -e $OUT/$name.tar.zst ]] || die "$OUT/$name exists: remove it first"
mkdir -p "$OUT"
tar --zstd -xf "$UP" -C "$OUT"
mv "$OUT/nativ64-linux-$base-x86_64" "$OUT/$name"
dir=$OUT/$name
# The launcher is this tree's; every other file is the package's.
rm -rf "$dir/nativ64/launcher"
mkdir -p "$dir/nativ64/launcher"
(cd "$ROOT" && git archive HEAD nativ64/launcher/nativ64-launcher nativ64/launcher/nativ64_launcher) | tar -xf - -C "$dir"
mv "$dir/GUIDE.md" "$dir/NATIV64-README.md" # Nativ64's whole README; the package's README.md is a short one
(cd "$ROOT" && git show HEAD:README.md) >"$dir/README.md"
install -m 755 "$ROOT/packaging/king-crimson/King Crimson" "$dir/King Crimson"
cp -r --reflink=auto "$PACK" "$dir/lib/vkx-shaders"
{
    echo
    echo "king-crimson $version"
    echo "source: https://github.com/dfmbrollins/king-crimson-nativ64 ($(git -C "$ROOT" rev-parse HEAD))"
    echo "programs and libraries: from the official nativ64-linux-$base package, unchanged (sha256 $(sha256sum "$UP" | cut -d' ' -f1))"
} >>"$dir/BUILD-INFO"
# Nothing of the packager's machine or settings.
for p in "$HOME" "/$(id -un)/"; do
    if grep -rlaF -- "$p" "$dir" | grep -q .; then grep -rlaF -- "$p" "$dir" >&2; die "files above hold $p"; fi
done
[[ -z $(find "$dir" \( -name config -o -name state -o -name owned-addons.txt -o -name nvngx_dlssnr.dll -o -name __pycache__ \) -not -path '*/node_modules/*' -print -quit) ]] || die "local files in the package"
tar --sort=name --owner=0 --group=0 --numeric-owner --mtime="@$(git -C "$ROOT" log -1 --format=%ct)" -C "$OUT" -cf - "$name" | zstd -q -T4 -15 -o "$OUT/$name.tar.zst"
(cd "$OUT" && sha256sum "$name.tar.zst" >"$name.tar.zst.sha256")
echo "made $OUT/$name.tar.zst"
