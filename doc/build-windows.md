WINDOWS BUILD NOTES
====================

Some notes on how to build kotia for Windows.

Most developers use cross-compilation from Ubuntu to build executables for
Windows. This is also used to build the release binaries.

Building on Windows itself is possible (for example using msys / mingw-w64),
but no one documented the steps to do this. If you are doing this, please contribute them.

Cross-compilation
-------------------

These steps can be performed on, for example, an Ubuntu VM. The depends system
will also work on other Linux distributions, however the commands for
installing the toolchain will be different.

Make sure you install the build requirements mentioned in
[build-unix.md](/doc/build-unix.md).
Then, install the toolchains and curl:

    sudo apt-get install g++-mingw-w64-i686 mingw-w64-i686-dev g++-mingw-w64-x86-64 mingw-w64-x86-64-dev curl

To build executables for Windows 32-bit:

    cd depends
    make HOST=i686-w64-mingw32 -j4
    cd ..
    ./configure --prefix=`pwd`/depends/i686-w64-mingw32
    make

To build executables for Windows 64-bit:

    cd depends
    make HOST=x86_64-w64-mingw32 -j4
    cd ..
    ./configure --prefix=`pwd`/depends/x86_64-w64-mingw32
    make

For further documentation on the depends system see [README.md](../depends/README.md) in the depends directory.

Qt6 x64 installer
-----------------

The commands above describe the inherited toolchain. For qKotia, replace the
legacy OpenSSL from `depends` with a MinGW-w64 build of OpenSSL 3.5 or later.
The Qt6 installer uses shared Qt6 for Windows x64, with matching native Qt6
tools (`moc`, `uic`, `rcc`, and `lrelease`) and a native `protoc` matching the
target Protobuf library. Use a single compatible MinGW-w64 ABI for the target
libraries and supply their paths in `CPPFLAGS`, `LDFLAGS`, and the configure
options.

From an out-of-tree build directory, with those paths set:

```sh
"$source/configure" --host=x86_64-w64-mingw32 --with-gui=qt6 \
  --with-qtdbus=no --with-qt-incdir="$qt6_headers" \
  --with-qt-libdir="$qt6_libs" --with-qt-bindir="$native_qt_tools" \
  --with-boost="$mingw_deps" --with-boost-libdir="$mingw_deps/lib" \
  --with-incompatible-bdb --disable-tests --disable-bench
make
```

Use a clean build directory after changing compiler or linker flags. Qt6 Windows
builds pass `-static-libstdc++` through Libtool to the four programs. Do not
override `LIBTOOL_APP_LDFLAGS` with an empty value: GCC 13 objects can then
import `_ZSt21ios_base_library_initv`, absent from the MSYS2 GCC 15.2 runtime.
Keep the SDK runtime DLLs for Qt and its plugins. Substituting GCC 13's DLL
would leave Qt6Core, qwindows and ICU without `__cxa_call_terminate`.

Stage the built executables and consensus DLL. When Libtool produces wrappers
in `src/` and `src/qt/`, take the real binaries from their `.libs/`
subdirectories. Add the Windows runtime DLLs and Qt plugins listed in
[`share/qkotia-win64.nsi`](../share/qkotia-win64.nsi), build information and
dependency license notices. `qt.conf` must set `Plugins = plugins` in the
`[Paths]` section. Install `pefile==2024.8.26` in the active Python 3.9+
environment. `make deploy` checks the NSIS file list, x64 architecture, and
named and ordinal imports against bundled exports before invoking NSIS.
Windows system libraries and runtime plugin loading still need native testing.

With NSIS 3.10 or later and absolute `payload` and `output` paths:

```sh
make deploy "WINDOWS_PAYLOAD=$payload"
# Or specify a different output filename:
python3 "$source/contrib/devtools/check-win64.py" "$payload"
makensis "-DPAYLOAD=$payload" "-DOUTPUT=$output" "$source/share/qkotia-win64.nsi"
```

On an offline Windows 10 x64 VM, install into a fresh directory, then run
from the source root in PowerShell with Python 3:

```powershell
$app = "$env:LOCALAPPDATA\Programs\qKotia"
$env:BITCOIND = "$app\kotiad.exe"
python qa/rpc-tests/pq-payments.py --srcdir="$app"
```

The test uses temporary Regtest wallets. Check GUI startup separately with
`kotia-qt.exe -regtest -connect=0 -listen=0 -staking=0 -datadir=<empty-directory>`.
For `generatetoaddress`, `maxtries` covers the entire request. Check the
returned array length and chain tip after the RPC completes; an intermediate
height alone does not establish that mining stopped.

