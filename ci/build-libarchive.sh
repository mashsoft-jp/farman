#!/usr/bin/env bash
# libarchive を版とハッシュを固定してソースからビルド・インストールする
# (macOS / Linux の CI 用)。
#
# Homebrew / apt の libarchive は版が固定できず、Ubuntu 22.04 の 3.6.0 や
# 古い bottle の既知 CVE をそのまま配布物に抱えてしまうため、CI では
# 公式リリースの tarball を SHA-256 で検証してからビルドする。
# Windows は vcpkg のオーバーレイポート (ci/vcpkg-ports/libarchive) で同じ版を使う。
#
# 使い方: ci/build-libarchive.sh <install-prefix>
# 環境変数 LIBARCHIVE_VERSION / LIBARCHIVE_SHA256 で版を指定する
# (ワークフローの env に置いた値を使う)。
set -euo pipefail

prefix="${1:?usage: build-libarchive.sh <install-prefix>}"
version="${LIBARCHIVE_VERSION:?LIBARCHIVE_VERSION is not set}"
sha256="${LIBARCHIVE_SHA256:?LIBARCHIVE_SHA256 is not set}"

case "$version" in
  [0-9]*.[0-9]*.[0-9]*) ;;
  *) echo "invalid LIBARCHIVE_VERSION: $version" >&2; exit 1 ;;
esac

work="$(mktemp -d)"
trap 'rm -rf "$work"' EXIT

tarball="libarchive-${version}.tar.xz"
url="https://github.com/libarchive/libarchive/releases/download/v${version}/${tarball}"
curl -fsSL --retry 3 -o "$work/$tarball" "$url"

# ハッシュが一致しなければ展開もしない
actual="$(shasum -a 256 "$work/$tarball" | awk '{print $1}')"
if [ "$actual" != "$sha256" ]; then
  echo "::error::SHA-256 mismatch for $tarball: expected $sha256, got $actual" >&2
  exit 1
fi

mkdir "$work/src"
tar -xJf "$work/$tarball" -C "$work/src" --strip-components 1

# 本体が使うのはライブラリだけなので、bsdtar などのツールとテストは作らない。
# 圧縮形式 (zlib / bzip2 / xz / zstd / lz4) と XML (xar) は従来の
# Homebrew / apt 版と同じく有効にする。依存が見つからないまま黙って
# 形式が減らないよう、主要なものは CMAKE_REQUIRE_FIND_PACKAGE で必須にする。
opts=(
  -DCMAKE_BUILD_TYPE=Release
  -DCMAKE_INSTALL_PREFIX="$prefix"
  -DCMAKE_INSTALL_LIBDIR=lib
  -DBUILD_SHARED_LIBS=ON
  -DENABLE_TEST=OFF
  -DENABLE_TAR=OFF
  -DENABLE_CPIO=OFF
  -DENABLE_CAT=OFF
  -DENABLE_UNZIP=OFF
  -DENABLE_WERROR=OFF
  -DENABLE_ZLIB=ON
  -DENABLE_BZip2=ON
  -DENABLE_LZMA=ON
  -DENABLE_ZSTD=ON
  -DENABLE_LZ4=ON
  -DENABLE_LIBB2=OFF
  -DENABLE_LZO=OFF
  -DENABLE_PCREPOSIX=OFF
  -DENABLE_PCRE2POSIX=OFF
  -DCMAKE_REQUIRE_FIND_PACKAGE_ZLIB=ON
  -DCMAKE_REQUIRE_FIND_PACKAGE_BZip2=ON
  -DCMAKE_REQUIRE_FIND_PACKAGE_LibLZMA=ON
)
if [ "$(uname -s)" = "Darwin" ]; then
  # 暗号は CommonCrypto (OS 標準)、XML は OS 標準の expat を使う。
  # xz / zstd / lz4 は Homebrew から。
  brew_prefix="$(brew --prefix)"
  opts+=(
    -DCMAKE_PREFIX_PATH="$brew_prefix"
    -DENABLE_OPENSSL=OFF
    -DENABLE_MBEDTLS=OFF
    -DENABLE_NETTLE=OFF
    -DENABLE_LIBXML2=OFF
    -DENABLE_EXPAT=ON
    # install name を絶対パスにする (@rpath のままだと macdeployqt が
    # 解決できないことがある)。Homebrew の keg と同じ形。
    -DCMAKE_INSTALL_NAME_DIR="$prefix/lib"
    # 本体 (CMakeLists.txt) の最小 macOS と揃える
    -DCMAKE_OSX_DEPLOYMENT_TARGET=12.0
  )
else
  # Ubuntu の libarchive13 と同じく暗号は nettle、XML は libxml2。
  opts+=(
    -DENABLE_OPENSSL=OFF
    -DENABLE_MBEDTLS=OFF
    -DENABLE_NETTLE=ON
    -DENABLE_LIBXML2=ON
    -DCMAKE_REQUIRE_FIND_PACKAGE_LibXml2=ON
    -DENABLE_ACL=ON
  )
fi

cmake -S "$work/src" -B "$work/build" "${opts[@]}"
jobs="$(getconf _NPROCESSORS_ONLN 2>/dev/null || echo 2)"
cmake --build "$work/build" --parallel "$jobs"
cmake --install "$work/build"

# 入ったヘッダの版が指定どおりかを確認する
header="$prefix/include/archive.h"
installed="$(awk '$1 == "#define" && $2 == "ARCHIVE_VERSION_ONLY_STRING" { gsub(/"/, "", $3); print $3 }' "$header")"
if [ "$installed" != "$version" ]; then
  echo "::error::$header is libarchive ${installed:-?}, expected ${version}" >&2
  exit 1
fi
echo "libarchive ${version} installed to ${prefix}"
