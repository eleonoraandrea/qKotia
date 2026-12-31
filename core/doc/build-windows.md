WINDOWS BUILD NOTES
====================

Below are some notes on how to build kotia for Windows.

The options known to work for building kotia on Windows are:

* On Linux, using the [Mingw-w64](https://www.mingw-w64.org/) cross compiler tool chain.
* On Windows, using [Windows Subsystem for Linux (WSL)](https://learn.microsoft.com/en-us/windows/wsl/about) and Mingw-w64.
* On Windows, using [Microsoft Visual Studio](https://visualstudio.microsoft.com). See [README.md](/build_msvc/README.md).

Other options which may work, but which have not been extensively tested are (please contribute instructions):

* On Windows, using a POSIX compatibility layer application such as [cygwin](https://www.cygwin.com/) or [msys2](https://www.msys2.org/).

The instructions below work on Ubuntu and Debian. Make sure the distribution's `g++-mingw-w64-x86-64-posix`
package meets the minimum required `g++` version specified in [dependencies.md](dependencies.md).

Installing Windows Subsystem for Linux
---------------------------------------

Follow the upstream installation instructions, available [here](https://learn.microsoft.com/en-us/windows/wsl/install).

Cross-compilation for Ubuntu and Windows Subsystem for Linux
------------------------------------------------------------

The steps below can be performed on Ubuntu or WSL. The depends system
will also work on other Linux distributions, however the commands for
installing the toolchain will be different.

First, install the general dependencies:

    sudo apt update
    sudo apt upgrade
    sudo apt install build-essential libtool autotools-dev automake pkg-config bsdmainutils cmake curl git

A host toolchain (`build-essential`) is necessary because some dependency
packages need to build host utilities that are used in the build process.

See [dependencies.md](dependencies.md) for a complete overview.

If you want to build the windows installer with `make deploy` you need [NSIS](https://nsis.sourceforge.io/Main_Page):

    sudo apt install nsis

Acquire the source in the usual way:

    git clone -b main https://github.com/eleonoraandrea/qKotia.git
    cd qKotia

## Building for 64-bit Windows

The first step is to install the mingw-w64 cross-compilation tool chain:

```sh
sudo apt install g++-mingw-w64-x86-64-posix
```

Once the toolchain is installed the build steps are common:

Note that for WSL the kotia source path MUST be somewhere in the default mount file system, for
example /usr/src/kotia, AND not under /mnt/d/. If this is not the case the dependency autoconf scripts will fail.
This means you cannot use a directory that is located directly on the host Windows file system to perform the build.

Additional WSL Note: WSL support for [launching Win32 applications](https://learn.microsoft.com/en-us/archive/blogs/wsl/windows-and-ubuntu-interoperability#launching-win32-applications-from-within-wsl)
results in `Autoconf` configure scripts being able to execute Windows Portable Executable files. This can cause
unexpected behaviour during the build, such as Win32 error dialogs for missing libraries. The recommended approach
is to temporarily disable WSL support for Win32 applications.

Build using:

    sudo bash -c "echo 0 > /proc/sys/fs/binfmt_misc/status" # Disable WSL support for Win32 applications.
    cd depends
    make HOST=x86_64-w64-mingw32
    cd ..
    ./autogen.sh
    CONFIG_SITE=$PWD/depends/x86_64-w64-mingw32/share/config.site ./configure --prefix=/
    make # use "-j N" for N parallel jobs
    sudo bash -c "echo 1 > /proc/sys/fs/binfmt_misc/status" # Enable WSL support for Win32 applications.

## Depends system

For further documentation on the depends system see [README.md](../depends/README.md) in the depends directory.

Installation
-------------

After building using the Windows subsystem it can be useful to copy the compiled
executables to a directory on the Windows drive in the same directory structure
as they appear in the release `.zip` archive. This can be done in the following
way. This will install to `c:\workspace\kotia`, for example:

    make install DESTDIR=/mnt/c/workspace/kotia

Qt6 x64 installer
-----------------

The inherited steps above describe the old Qt5/depends route. For qKotia 2.0.29
the desktop GUI requires Qt 6.2 or later (the tested Linux build uses Qt 6.10.2).
Use a MinGW-w64 build of OpenSSL 3.5 or later instead of the legacy OpenSSL in
`depends`. The Windows Qt6 installer uses shared Qt6 for Windows x64, with
matching native Qt6 tools (`moc`, `uic`, `rcc`, and `lrelease`) and a native
`protoc` matching the target Protobuf library. Use a single compatible
MinGW-w64 ABI for the target libraries and supply their paths in `CPPFLAGS`,
`LDFLAGS`, and the configure options.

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
builds pass `-static-libstdc++` through Libtool to the application programs. Do
not override `LIBTOOL_APP_LDFLAGS` with an empty value: GCC 13 objects can then
import `_ZSt21ios_base_library_initv`, absent from the MSYS2 GCC 15.2 runtime.
Keep the SDK runtime DLLs for Qt and its plugins. Substituting GCC 13's DLL
would leave Qt6Core, qwindows and ICU without `__cxa_call_terminate`.

Stage the built executables. When Libtool produces wrappers in `src/` and
`src/qt/`, take the real binaries from their `.libs/` subdirectories. Add the
Windows runtime DLLs and Qt plugins listed in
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

On an offline Windows 10 x64 VM, install into a fresh directory, then run from
the source root in PowerShell with Python 3:

```powershell
$app = "$env:LOCALAPPDATA\Programs\qKotia"
$env:BITCOIND = "$app\kotiad.exe"
python test/functional/wallet_stealth.py --srcdir="$app"
python test/functional/wallet_pqmultisig.py --srcdir="$app"
```

The tests use temporary Regtest wallets. Check GUI startup separately with
`kotia-qt.exe -regtest -connect=0 -listen=0 -staking=0 -datadir=<empty-directory>`.
