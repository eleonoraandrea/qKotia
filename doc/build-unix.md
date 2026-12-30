UNIX BUILD NOTES
====================
Some notes on how to build kotia in Unix.

(For BSD specific instructions, see `build-*bsd.md` in this directory.)

To Build
---------------------

```bash
./autogen.sh
./configure
make # use "-j N" for N parallel jobs
make install # optional
```

See below for instructions on how to [install the dependencies on popular Linux
distributions](#linux-distribution-specific-instructions), or the
[dependencies](#dependencies) section for a complete overview.

## Memory Requirements

C++ compilers are memory-hungry. It is recommended to have at least 1.5 GB of
memory available when compiling kotia. On systems with less, gcc can be
tuned to conserve memory with additional CXXFLAGS:


    ./configure CXXFLAGS="--param ggc-min-expand=1 --param ggc-min-heapsize=32768"

Alternatively, or in addition, debugging information can be skipped for compilation. The default compile flags are
`-g -O2`, and can be changed with:

    ./configure CXXFLAGS="-g0"

Finally, clang (often less resource hungry) can be used instead of gcc, which is used by default:

    ./configure CXX=clang++ CC=clang

## Linux Distribution Specific Instructions

### Ubuntu & Debian

#### Dependency Build Instructions

Build requirements:

    sudo apt-get install build-essential libtool autotools-dev automake pkg-config bsdmainutils python3

Now, you can either build from self-compiled [depends](#dependencies) or install the required dependencies:

    sudo apt-get install libevent-dev libboost-dev libssl-dev

OpenSSL 3.5 or later is required for Q addresses (ML-DSA-44).

SQLite is required for the descriptor wallet, which every wallet with 12 words is:

    sudo apt install libsqlite3-dev

Berkeley DB is only required for the legacy wallet, the wallet of all older versions. Build version 5.3
[yourself](#berkeley-db), like for the distributed executables. The package `libdb5.3++-dev` of Ubuntu and Debian has the
same version, but use it only for tests: the file of a legacy wallet can still have private keys in clear text after
encryption.

Wallet files that were opened by a program with a later version of Berkeley DB can become unreadable for programs with
version 5.3. If you do not care about that, pass `--with-incompatible-bdb` to configure.

To build kotia without wallet, see [*Disable-wallet mode*](#disable-wallet-mode)

Optional port mapping libraries (see: `--with-miniupnpc` and `--with-natpmp`):

    sudo apt install libminiupnpc-dev libnatpmp-dev

ZMQ dependencies (provides ZMQ API):

    sudo apt-get install libzmq3-dev

User-Space, Statically Defined Tracing (USDT) dependencies:

    sudo apt install systemtap-sdt-dev

GUI dependencies:

If you want to build kotia-qt, make sure that the required packages for Qt development
are installed. Qt 6 (6.2 or later) is necessary to build the GUI.
To build without GUI pass `--without-gui` or `--with-gui=no`.

To build with Qt 6 you need the following (names vary by release; Qt 6.10 is used in the tested build):

    sudo apt-get install qt6-base-dev qt6-tools-dev qt6-tools-dev-tools

Additionally, to support Wayland protocol for modern desktop environments:

    sudo apt install qt6-wayland

libqrencode (optional) can be installed with:

    sudo apt-get install libqrencode-dev

Once these are installed, they will be found by configure and a kotia-qt executable will be
built by default.


### Fedora

#### Dependency Build Instructions

Build requirements:

    sudo dnf install gcc-c++ libtool make autoconf automake python3

Now, you can either build from self-compiled [depends](#dependencies) or install the required dependencies:

    sudo dnf install libevent-devel boost-devel openssl-devel

SQLite is required for the descriptor wallet, which every wallet with 12 words is:

    sudo dnf install sqlite-devel

Berkeley DB is only required for the legacy wallet, the wallet of all older versions. Build version 5.3
[yourself](#berkeley-db), like for the distributed executables. The packages `libdb-devel` and `libdb-cxx-devel` of Fedora
have the same version, but use them only for tests: the file of a legacy wallet can still have private keys in clear text
after encryption.

To build kotia without wallet, see [*Disable-wallet mode*](#disable-wallet-mode)

Optional port mapping libraries (see: `--with-miniupnpc` and `--with-natpmp`):

    sudo dnf install miniupnpc-devel libnatpmp-devel

ZMQ dependencies (provides ZMQ API):

    sudo dnf install zeromq-devel

User-Space, Statically Defined Tracing (USDT) dependencies:

    sudo dnf install systemtap-sdt-devel

GUI dependencies:

If you want to build kotia-qt, make sure that the required packages for Qt development
are installed. Qt 6 (6.2 or later) is necessary to build the GUI.
To build without GUI pass `--without-gui` or `--with-gui=no`.

To build with Qt 6 you need the following:

    sudo dnf install qt6-qttools-devel qt6-qtbase-devel

Additionally, to support Wayland protocol for modern desktop environments:

    sudo dnf install qt6-qtwayland

libqrencode (optional) can be installed with:

    sudo dnf install qrencode-devel

Once these are installed, they will be found by configure and a kotia-qt executable will be
built by default.

## Dependencies

See [dependencies.md](dependencies.md) for a complete overview, and
[depends](/depends/README.md) on how to compile them yourself, if you wish to
not use the packages of your Linux distribution.

### Berkeley DB

The legacy wallet uses Berkeley DB. To ensure backwards compatibility it is
recommended to use Berkeley DB 5.3. The one in depends is built with
`--enable-umrw`. Without this option, a new page of a file keeps what was in
memory before, and that can be private keys in clear text. The packages of Linux
distributions are built without it, and `wallet_encryption.py --legacy-wallet`
fails with them. If you don't want to use any other libraries built in depends,
you can do:
```bash
make -C depends NO_BOOST=1 NO_LIBEVENT=1 NO_OPENSSL=1 NO_QT=1 NO_SQLITE=1 NO_NATPMP=1 NO_UPNP=1 NO_ZMQ=1 NO_USDT=1
...
to: /path/to/kotia/depends/x86_64-pc-linux-gnu
```
and configure using the following:
```bash
export BDB_PREFIX="/path/to/kotia/depends/x86_64-pc-linux-gnu"

./configure \
    BDB_LIBS="-L${BDB_PREFIX}/lib -ldb_cxx-5.3" \
    BDB_CFLAGS="-I${BDB_PREFIX}/include"
```

**Note**: Make sure that `BDB_PREFIX` is an absolute path.

**Note**: You only need Berkeley DB if the legacy wallet is enabled (see [*Disable-wallet mode*](#disable-wallet-mode)).

Disable-wallet mode
--------------------
When the intention is to only run a P2P node, without a wallet, kotia can
be compiled in disable-wallet mode with:

    ./configure --disable-wallet

In this case there is no dependency on SQLite or Berkeley DB.

Mining is also possible in disable-wallet mode using the `getblocktemplate` RPC call.

Additional Configure Flags
--------------------------
A list of additional configure flags can be displayed with:

    ./configure --help


Setup and Build Example: Arch Linux
-----------------------------------
This example lists the steps necessary to setup and build a command line only distribution of the latest changes on Arch Linux:

    pacman --sync --needed autoconf automake boost gcc git libevent libtool make pkgconf python sqlite
    git clone -b main https://github.com/eleonoraandrea/qKotia.git
    cd qKotia
    ./autogen.sh
    ./configure
    make check
    ./src/kotiad

If you intend to work with legacy Berkeley DB wallets, see [Berkeley DB](#berkeley-db) section.
