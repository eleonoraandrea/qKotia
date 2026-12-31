package=openssl
$(package)_version=3.5.10
$(package)_download_path=https://github.com/openssl/openssl/releases/download/$(package)-$($(package)_version)
$(package)_file_name=$(package)-$($(package)_version).tar.gz
$(package)_sha256_hash=809c73022dfbda5dc7c6c6908cb838d59cbbace61c02f4e6b5cbf0b3c456ca03

# Only libcrypto is needed, for the ML-DSA-44 keys and signatures of the Q addresses. The parts that
# the programs do not use are left out.
#
# no-autoload-config and no-dso: whether a signature is valid must not depend on an openssl.cnf or on
# modules of the computer that the program runs on.
#
# _WIN32_WINNT is the same Windows version as in configure.ac.
define $(package)_set_vars
  $(package)_config_opts=--prefix=$(host_prefix) --libdir=lib --openssldir=$(host_prefix)/etc/openssl
  $(package)_config_opts+=no-apps no-autoload-config no-docs no-dso no-engine no-legacy no-shared no-tests
  $(package)_config_opts+=no-cmp no-cms no-comp no-ct no-http no-psk no-rfc3779 no-sock no-srp no-srtp no-tls no-ts no-winstore
  $(package)_config_opts+=no-aria no-bf no-blake2 no-camellia no-cast no-chacha no-cmac no-des no-dh no-dsa no-ec
  $(package)_config_opts+=no-idea no-md4 no-ml-kem no-ocb no-poly1305 no-rc2 no-rc4 no-rmd160 no-scrypt no-seed
  $(package)_config_opts+=no-siphash no-slh-dsa no-sm3 no-sm4 no-whirlpool
  $(package)_config_opts_i686_linux=linux-x86
  $(package)_config_opts_x86_64_linux=linux-x86_64
  $(package)_config_opts_arm_linux=linux-armv4
  $(package)_config_opts_aarch64_linux=linux-aarch64
  $(package)_config_opts_powerpc64_linux=linux-ppc64
  $(package)_config_opts_powerpc64le_linux=linux-ppc64le
  $(package)_config_opts_riscv32_linux=linux32-riscv32
  $(package)_config_opts_riscv64_linux=linux64-riscv64
  $(package)_config_opts_s390x_linux=linux64-s390x
  $(package)_config_opts_x86_64_freebsd=BSD-x86_64
  $(package)_config_opts_x86_64_netbsd=BSD-x86_64
  $(package)_config_opts_x86_64_openbsd=BSD-x86_64
  $(package)_config_opts_x86_64_darwin=darwin64-x86_64
  $(package)_config_opts_aarch64_darwin=darwin64-arm64
  $(package)_config_opts_x86_64_mingw32=mingw64
  $(package)_cflags+=-std=gnu11
  $(package)_cppflags_mingw32=-D_WIN32_WINNT=0x0601

  ifeq ($(NO_HARDEN),)
  $(package)_cppflags+=-D_FORTIFY_SOURCE=3
  endif
endef

define $(package)_config_cmds
  ./Configure $($(package)_config_opts) \
    CC="$($(package)_cc)" AR="$($(package)_ar)" RANLIB="$($(package)_ranlib)" \
    CFLAGS="$($(package)_cflags)" CPPFLAGS="$($(package)_cppflags)"
endef

define $(package)_build_cmds
  $(MAKE) build_libs
endef

define $(package)_stage_cmds
  $(MAKE) DESTDIR=$($(package)_staging_dir) install_dev
endef

define $(package)_postprocess_cmds
  rm -rf bin lib/cmake lib/libssl.a lib/pkgconfig/libssl.pc lib/pkgconfig/openssl.pc
endef
