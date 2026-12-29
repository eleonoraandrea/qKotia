# The build system for the packages for Windows, see README.md. The programs are built on Linux.
FROM debian:12@sha256:b67460dbc208490b4a9bc304fbf64bdbba683ac535343686e2fe5639eeffd9e6

RUN export DEBIAN_FRONTEND=noninteractive \
  && apt-get -o Acquire::Retries=3 update \
  && apt-get -o Acquire::Retries=3 install -y --no-install-recommends \
    autoconf automake binutils bison bsdextrautils ca-certificates cmake curl file g++ gcc libtool make patch perl \
    pkg-config python3 xz-utils \
    g++-mingw-w64-x86-64-posix nsis zip \
  && rm -rf /var/lib/apt/lists/*

ENV HOME=/tmp
WORKDIR /src
