#!/usr/bin/env bash
set -euo pipefail

root=$(cd -- "$(dirname -- "$0")" && pwd)
: "${ANDROID_NDK_ROOT:?Set ANDROID_NDK_ROOT to Android NDK r27c}"
: "${BUILD_ROOT:=$root/.build}"
jobs=${JOBS:-6}
abi=${1:-arm64-v8a}
case "$abi" in
    arm64-v8a) host=aarch64-linux-android; ssl_target=android-arm64 ;;
    x86_64) host=x86_64-linux-android; ssl_target=android-x86_64 ;;
    *) printf 'Unsupported ABI: %s\n' "$abi" >&2; exit 2 ;;
esac
toolchain="$ANDROID_NDK_ROOT/toolchains/llvm/prebuilt/linux-x86_64/bin"
api=28
prefix="$BUILD_ROOT/deps/$abi"
work="$BUILD_ROOT/core/$abi"
downloads="$BUILD_ROOT/downloads"
mkdir -p "$prefix/include" "$prefix/lib/pkgconfig" "$work" "$downloads" "$root/native/$abi"

export PATH="$toolchain:$PATH"
export CC="$toolchain/$host$api-clang"
export CXX="$toolchain/$host$api-clang++"
export AR="$toolchain/llvm-ar" RANLIB="$toolchain/llvm-ranlib" STRIP="$toolchain/llvm-strip"

fetch() (
    url=$1
    checksum=$2
    name=${url##*/}
    cd "$downloads"
    exec 9>".${name}.lock"
    flock 9
    if ! printf '%s  %s\n' "$checksum" "$name" | sha256sum --status -c >/dev/null 2>&1; then
        curl --fail --location --silent --show-error --retry 2 "$url" -o "$name.part"
        printf '%s  %s\n' "$checksum" "$name.part" | sha256sum -c >&2
        mv "$name.part" "$name"
    fi
    printf '%s/%s\n' "$downloads" "$name"
)

extract() {
    mkdir -p "$work/$1"
    tar -xf "$2" --strip-components=1 -C "$work/$1"
}

if [[ ! -f "$prefix/include/boost/version.hpp" ]]; then
    boost=$(fetch 'https://archives.boost.io/release/1.81.0/source/boost_1_81_0.tar.gz' \
        205666dea9f6a7cfed87c7a6dfbeb52a2c1b9de55712c9c1a87735d7181452b6)
    tar -xf "$boost" --strip-components=1 -C "$prefix/include" boost_1_81_0/boost
fi

if [[ ! -f "$prefix/lib/libcrypto.a" ]]; then
    openssl=$(fetch 'https://github.com/openssl/openssl/releases/download/openssl-3.5.10/openssl-3.5.10.tar.gz' \
        809c73022dfbda5dc7c6c6908cb838d59cbbace61c02f4e6b5cbf0b3c456ca03)
    extract openssl "$openssl"
    (
        cd "$work/openssl"
        # The default provider is linked in. No app, config or provider module to deploy.
        export ANDROID_NDK_HOME="$ANDROID_NDK_ROOT"
        env -u CC -u CXX ./Configure "$ssl_target" "-D__ANDROID_API__=$api" \
            --prefix="$prefix" --libdir=lib no-shared no-tests no-apps no-docs \
            no-autoload-config no-module no-dso no-engine no-legacy no-ssl no-quic
        make -j"$jobs" build_libs
        make install_dev
    )
fi

if [[ ! -f "$prefix/lib/libevent.a" ]]; then
    event=$(fetch 'https://github.com/libevent/libevent/releases/download/release-2.1.12-stable/libevent-2.1.12-stable.tar.gz' \
        92e6de1be9ec176428fd2367677e61ceffc2ee1cb119035037a27d346b0403bb)
    extract libevent "$event"
    (
        cd "$work/libevent"
        ./configure --host="$host" --prefix="$prefix" --disable-openssl \
            --disable-shared --disable-samples --disable-libevent-regress CFLAGS='-O2 -fPIC'
        make -j"$jobs"
        make install
    )
fi

if [[ ! -f "$prefix/lib/libsqlite3.a" ]]; then
    sqlite=$(fetch 'https://sqlite.org/2022/sqlite-autoconf-3380500.tar.gz' \
        5af07de982ba658fd91a03170c945f99c971f6955bc79df3266544373e39869c)
    extract sqlite "$sqlite"
    (
        cd "$work/sqlite"
        ./configure --host="$host" --prefix="$prefix" --disable-shared \
            --disable-readline --disable-dynamic-extensions CFLAGS='-O2 -fPIC'
        make -j"$jobs" libsqlite3.la
        make install-libLTLIBRARIES install-includeHEADERS install-pkgconfigDATA
    )
fi

(
    cd "$root/core"
    flock 9
    if [[ ! -x configure ]]; then ./autogen.sh; fi
) 9>"$BUILD_ROOT/autogen.lock"

mkdir -p "$work/node"
cd "$work/node"
export PKG_CONFIG_PATH=
export PKG_CONFIG_LIBDIR="$prefix/lib/pkgconfig"
"$root/core/configure" --host="$host" --without-gui --without-bdb --with-sqlite=yes \
    --with-boost="$prefix" --disable-tests --disable-bench --disable-fuzz-binary \
    --disable-zmq --without-miniupnpc --without-natpmp --disable-man \
    --disable-util-cli --disable-util-tx --disable-util-wallet --disable-util-util \
    CXXFLAGS='-O2 -g0' CFLAGS='-O2 -g0' CPPFLAGS="-I$prefix/include" \
    LDFLAGS="-L$prefix/lib -static-libstdc++ -Wl,-z,max-page-size=16384" \
    ac_cv_func_getauxval=yes
make -j"$jobs" -C src kotiad
"$STRIP" -o "$root/native/$abi/libkotia_node.so" src/kotiad
