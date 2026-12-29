# Packages of qKotia

GitHub builds the packages from the code in this repository. [build.yml](/.github/workflows/build.yml) has the steps, and the page
[Actions](https://github.com/tbuuol/qKotia/actions) shows every build and how its tests ended.

| Package | For |
|---|---|
| `qKotia-28.4.0-linux-x86_64.tar.gz` | Linux |
| `qKotia-28.4.0-windows-x86_64-setup.exe` | Windows, installs the programs |
| `qKotia-28.4.0-windows-x86_64.zip` | Windows, only to unpack |
| `SHA256SUMS` | the checksums of the three |

## Check a package

Every file has a signed proof of where it comes from. GitHub signs it during the build, and it names the commit: so everybody can
read the code and the steps that the package was made from. A file from somewhere else does not have it.

With [`gh`](https://cli.github.com/), the command line program of GitHub:

    gh attestation verify qKotia-28.4.0-linux-x86_64.tar.gz --repo tbuuol/qKotia

This has to end with a success, and it has to name the repository `tbuuol/qKotia` and the workflow
`.github/workflows/build.yml` on the branch `main`. The packages of 28.4.0 come from the branch `kotia-28`.

Without `gh`, get the checksum of your file. On Linux:

    sha256sum qKotia-28.4.0-linux-x86_64.tar.gz

On Windows, in PowerShell:

    Get-FileHash qKotia-28.4.0-windows-x86_64-setup.exe

Then look for the same number in the list of all [proofs](https://github.com/tbuuol/qKotia/attestations) of this repository.

The proof tells where a package comes from. It does not tell that the program has no errors.

## How GitHub builds them

1. **Build system.** [docker.sh](docker.sh) makes it from a fixed image: Ubuntu 22.04 for Linux, Debian 12 for Windows.
2. **Libraries.** The recipes in [depends](/depends/README.md) load the source code of all libraries, compare the checksums and
   build them. They become a part of the programs.
3. **Programs and packages.** [build.sh](build.sh) builds them with the options of the releases of Bitcoin Core.
4. **Tests on Linux.** All unit tests, all tests of the window, and the functional tests of the parts that are different in Kotia.
   Then [try.sh](try.sh) tries the finished package: wallets, all kinds of addresses, payments, a restart, a passphrase and
   staking, on a private chain, and an update from a data folder of 2.0.27.
5. **Tests on Windows** (Windows Server 2025). The setup program, the same trial and all unit tests.
6. **Proof.** Only if all of this went well, the files get their checksums and the signed proof.

This also works in a fork of this repository. There Actions is off until the owner switches it on, on the page *Actions* of the
fork. It builds what is pushed to the branch `main` after that.

The recipes of Bitcoin Core for Guix ([contrib/guix](/contrib/guix)) are still in the source code, but we do not use them.

## Build one on your own computer

It needs Linux with Docker and git, 20 GB of free space and some patience.

    git clone -b main https://github.com/tbuuol/qKotia
    cd qKotia
    contrib/release/docker.sh linux

`contrib/release/docker.sh windows` makes the packages for Windows. The results are in `build/out`, and the output of every step is
in `build/logs`.

All versions and times and the order of the files are fixed, so the same commit should give the same package. We have not compared two
builds yet, so we do not promise it. Ubuntu and Debian also bring out new versions of their compilers from time to time.
