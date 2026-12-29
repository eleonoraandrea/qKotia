# The build system for the Linux package, see README.md.
#
# Ubuntu 22.04, because programs that are built on it run on every Linux with glibc 2.35 or newer.
FROM ubuntu:22.04@sha256:f8094bc50f643efc04935a4bc01e4050c7e117cfaefc6653c8215aa876f7762f

# The last three lines are the libraries that the release notes name for kotia-qt. Its tests run in this system and show whether
# the list is complete.
RUN export DEBIAN_FRONTEND=noninteractive \
  && apt-get -o Acquire::Retries=3 update \
  && apt-get -o Acquire::Retries=3 install -y --no-install-recommends \
    autoconf automake binutils bison bsdextrautils ca-certificates cmake curl file g++-12 gcc-12 libtool make patch perl \
    pkg-config python3 xz-utils \
    libfontconfig1 libfreetype6 libxcb1 libxcb-icccm4 libxcb-image0 libxcb-keysyms1 libxcb-randr0 libxcb-render0 \
    libxcb-render-util0 libxcb-shape0 libxcb-shm0 libxcb-sync1 libxcb-xfixes0 libxcb-xkb1 libxkbcommon0 \
    libxkbcommon-x11-0 \
  && for tool in cpp g++ gcc gcc-ar gcc-nm gcc-ranlib; do ln -s "/usr/bin/$tool-12" "/usr/local/bin/$tool"; done \
  && ln -s gcc /usr/local/bin/cc \
  && ln -s g++ /usr/local/bin/c++ \
  && rm -rf /var/lib/apt/lists/*

ENV HOME=/tmp
WORKDIR /src
