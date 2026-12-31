#!/usr/bin/env bash
set -euo pipefail

root=$(cd -- "$(dirname -- "$0")" && pwd)
: "${QT_ROOT:?Qt 6.10.2 directory containing the Android and desktop kits}"
: "${ANDROID_HOME:?Android SDK directory}"
: "${ANDROID_NDK_ROOT:=$ANDROID_HOME/ndk/27.2.12479018}"
: "${BUILD_ROOT:=$root/.build}"
export ANDROID_HOME ANDROID_NDK_ROOT
export QKOTIA_NODE_LIBRARIES="$root/native"

case "${1:-arm64-v8a}" in
    arm64-v8a) kit=android_arm64_v8a ;;
    x86_64) kit=android_x86_64 ;;
    *) printf 'Use arm64-v8a or x86_64\n' >&2; exit 2 ;;
esac
regtest=OFF
profile=Release
if [[ ${2:-} == regtest ]]; then
    regtest=ON
    profile=Debug
fi

build="$BUILD_ROOT/app-$kit-$profile"
"$QT_ROOT/$kit/bin/qt-cmake" -S "$root/app" -B "$build" -G Ninja \
    -DCMAKE_MAKE_PROGRAM="${NINJA:-$(command -v ninja)}" \
    -DCMAKE_BUILD_TYPE="$profile" -DQT_HOST_PATH="$QT_ROOT/gcc_64" \
    -DANDROID_SDK_ROOT="$ANDROID_HOME" -DANDROID_NDK_ROOT="$ANDROID_NDK_ROOT" \
    -DANDROID_PLATFORM=android-28 -DQKOTIA_REGTEST="$regtest"
cmake --build "$build" --target apk
find "$build/android-build" -name '*.apk' -print
