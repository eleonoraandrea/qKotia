#!/usr/bin/env bash
# build.sh linux|windows [part...]: builds a package of qKotia, or runs only some parts of that.
# It belongs into the build system that docker.sh makes, see README.md.
export LC_ALL=C.UTF-8 TZ=UTC
set -euo pipefail

root="$(cd "$(dirname "$0")/../.." && pwd)"
system=${1:-}
case "$system" in
  linux)
    host=x86_64-pc-linux-gnu
    flags="-O2"
    link_flags="-Wl,--as-needed -static-libstdc++ -Wl,-O2"
    options=()
    strip=strip
    parts=(libraries programs package unit_tests window_tests functional_tests trial)
    ;;
  windows)
    host=x86_64-w64-mingw32
    flags="-O2 -fno-ident"
    link_flags="-Wl,--no-insert-timestamp"
    options=(--disable-gui-tests)
    strip=x86_64-w64-mingw32-strip
    parts=(libraries programs package) # the tests need Windows, see .github/workflows/build.yml
    ;;
  *)
    echo "build.sh linux|windows [part...]" >&2
    exit 1
    ;;
esac
shift
[ $# -eq 0 ] || parts=("$@")

version="$(sed -n 's/^define(_CLIENT_VERSION_\(MAJOR\|MINOR\|BUILD\), \([0-9]*\))$/\2/p' "$root/configure.ac" | paste -s -d .)"
name="qKotia-$version"
tree="$root/build/$system" # a copy of the source code, the programs are built in it
out="$root/build/out"
jobs=${JOBS:-$(nproc)}

# The libraries that are linked into the programs
libraries() {
  make -C "$root/depends" HOST="$host" LOG=1 -j"$jobs"
}

# The programs and their tests, with the options of the releases of Bitcoin Core (contrib/guix/libexec/build.sh)
programs() {
  mkdir -p "$tree"
  tar --create --file=- --directory="$root" --anchored --exclude=./.git --exclude=./build --exclude=./depends . \
    | tar --extract --file=- --directory="$tree"
  cd "$tree"
  ./autogen.sh
  CONFIG_SITE="$root/depends/$host/share/config.site" ./configure --prefix=/ \
    --disable-ccache --disable-maintainer-mode --disable-dependency-tracking \
    --enable-reduce-exports --disable-bench --disable-fuzz-binary "${options[@]}" \
    CFLAGS="$flags" CXXFLAGS="$flags" LDFLAGS="$link_flags"
  sed -i.old 's/-lstdc++ //g' config.status libtool
  make -j"$jobs"
}

package() {
  : "${SOURCE_DATE_EPOCH:?is not set. docker.sh sets it to the time of the commit}"
  cd "$tree"
  rm -rf installed
  mkdir -p "installed/$name" installed/tests "$out"
  make install DESTDIR="$tree/installed/$name"

  cd installed
  find . -name "lib*.la" -delete
  find . -name "lib*.a" -delete
  mv "$name"/bin/test_* tests/ # these are not for users
  find "$name/bin" tests -type f -exec "$strip" {} \;
  cp "$tree/COPYING" "$tree/share/examples/kotia.conf" "$name/"
  cp -r "$tree/share/licenses" "$name/share/"
  mkdir -p "$name/share/rpcauth"
  cp "$tree/share/rpcauth/README.md" "$tree/share/rpcauth/rpcauth.py" "$name/share/rpcauth/"

  case "$system" in
    linux)
      cp "$tree/README.md" "$name/"
      tar --create --file=- --sort=name --mtime="@$SOURCE_DATE_EPOCH" --owner=0 --group=0 --numeric-owner \
        --mode='u+rw,go+r-w,a+X' "$name" | gzip -9n > "$out/$name-linux-x86_64.tar.gz"

      # The release notes promise that a system with glibc 2.35 can start the programs, without a C++ library of its own
      newest="$(readelf -VW "$name"/bin/* | grep -oE 'GLIBC_[0-9.]+' | sort -Vu | tail -n 1)"
      echo "The programs need $newest"
      if [ "$(printf '%s\n' "$newest" GLIBC_2.35 | sort -V | tail -n 1)" != GLIBC_2.35 ] \
        || readelf -dW "$name"/bin/* | grep 'libstdc++'; then
        echo "error: a system with glibc 2.35 can not start them"
        exit 1
      fi
      ;;
    windows)
      cp "$tree/doc/README_windows.txt" "$name/readme.txt"
      find "$name" -exec touch --no-dereference --date="@$SOURCE_DATE_EPOCH" {} +
      rm -f "$out/$name-windows-x86_64.zip" "$out/$name-windows-x86_64-setup.exe"
      find "$name" | sort | zip -q -X -@ "$out/$name-windows-x86_64.zip"
      make -C "$tree" deploy BITCOIN_WIN_INSTALLER="$out/$name-windows-x86_64-setup.exe"
      test -s "$out/$name-windows-x86_64-setup.exe"
      ;;
  esac
  cd "$out"
  sha256sum "$name-$system"-*
}

unit_tests() {
  "$tree/src/test/test_kotia"
}

window_tests() {
  QT_QPA_PLATFORM=minimal "$tree/src/qt/test/test_kotia-qt"
}

# The tests of the parts that are special for Kotia. Those that have two kinds run for both kinds of wallets.
functional_tests() {
  "$tree/test/functional/test_runner.py" --jobs="$jobs" --timeout-factor=4 --combinedlogslen=200 \
    feature_abortnode.py feature_addrman.py feature_blocksdir.py feature_blocksxor.py feature_config_args.py \
    feature_loadblock.py feature_newaddresses.py feature_p2mr.py feature_reindex.py feature_update.py mempool_dust.py \
    mining_basic.py p2p_dns_seeds.py rpc_blockchain.py rpc_validateaddress.py tool_wallet.py wallet_migration.py \
    wallet_mnemonic.py wallet_multiwallet.py wallet_p2mr.py wallet_pqaddress.py wallet_staking.py
}

# A short trial of the programs in the package
trial() {
  "$root/contrib/release/try.sh" "$tree/installed/$name/bin" "$(mktemp -d)/chain"
}

if [ -n "${BUILD_PART:-}" ]; then
  "$BUILD_PART"
else
  for part in "${parts[@]}"; do
    declare -F "$part" > /dev/null || { echo "There is no part $part" >&2; exit 1; }
    BUILD_PART=$part "$root/contrib/release/run.sh" "$system-$part" "$0" "$system"
  done
fi
