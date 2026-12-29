# Release process

How a new version of qKotia is made. GitHub builds the packages, see
[contrib/release/README.md](/contrib/release/README.md).

## Before

1. Set the version in `configure.ac`. The first number is that of the Bitcoin Core version it is based on.
2. If options of the programs have changed, make the manual pages again
   ([gen-manpages.py](/contrib/devtools/README.md#gen-manpagespy)) and the example of the configuration file
   ([gen-kotia-conf.sh](/contrib/devtools/README.md#gen-kotia-confsh)).
3. Write [release-notes.md](release-notes.md) and an entry in [CHANGELOG.md](/CHANGELOG.md). The notes of the last version go to
   `doc/release-notes/`.
4. If rules of the chain have changed, update [kotia-rules.md](kotia-rules.md), and [bips.md](bips.md) as well.
5. For every bigger version: set `nMinimumChainWork`, `defaultAssumeValid` and `chainTxData` in `src/kernel/chainparams.cpp` to
   newer values.

## The packages

1. Push the commit to the branch `kotia-28` and wait until all steps of the build have ended well.
2. Download the file `packages` from the page of the build. It has the packages and `SHA256SUMS`.
3. [Check them](/contrib/release/README.md#check-a-package) and start the programs once.

## Publish

1. Put the tag `v` and the version on the commit that was built.
2. Make a release from this tag, with the release notes as its text and all files of `packages`.
3. Never replace a file of a release. If something is wrong, make a new version.
