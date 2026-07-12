# xra137 third-party provenance

This directory vendors the exact production inputs approved for the standalone
`tools/xra137` identity layer.  No current xra137 executable links these
dependencies.  `xra137_identity_dependencies` is a leaf-only CMake interface
for later identity code; it exposes the tool-local header dependencies and
links the single Ryu binary64 implementation when a future target explicitly
opts in.

## Immutable retrieval evidence

Each source archive was obtained from its full GitHub codeload commit URL and
verified before extraction.  The archives were extracted into a fresh temporary
directory; no pre-extracted staged source tree was used.

| Upstream | Release/tag context | Immutable commit | Codeload retrieval URL | Archive SHA-256 |
| --- | --- | --- | --- | --- |
| [nlohmann/json](https://github.com/nlohmann/json) | v3.12.0 | `55f93686c01528224f448c19128836e7df245f72` | `https://codeload.github.com/nlohmann/json/tar.gz/55f93686c01528224f448c19128836e7df245f72` | `67f4cdd9ca930c9c1e130af4a437c7fc98fab77a2846fc2d2a14b4943831f8ef` |
| [ulfjack/ryu](https://github.com/ulfjack/ryu) | v2.0 | `72e18e8d14d4392a4a3261f37cde248e4fbedbec` | `https://codeload.github.com/ulfjack/ryu/tar.gz/72e18e8d14d4392a4a3261f37cde248e4fbedbec` | `484b5f16b0c0eee01b10a4993fcda8c2cb7527a794f93239c594af31ae72c135` |
| [okdshin/PicoSHA2](https://github.com/okdshin/PicoSHA2) | v1.0.1 | `161cb3fc4170fa7a3eca9e582cebd27cc4d1fe29` | `https://codeload.github.com/okdshin/PicoSHA2/tar.gz/161cb3fc4170fa7a3eca9e582cebd27cc4d1fe29` | `6cf473a00c98298d3ddee0aed853e3c799791f49dbc01c996ea46cb248e85802` |

The `Raw retrieval URL` below is the immutable GitHub raw URL for the exact
upstream file.  All listed payload bytes were retrieved from the corresponding
verified codeload archive above, then copied without transformation.

fast_float is the exception to that archive procedure.  Its official v8.2.10
amalgamated header was retrieved from the release asset linked below, while its
license was retrieved through the immutable raw URL for commit
`34164f547b7df3f5d794ff67e9f885c36819ebfc`.  Git tags and release assets can be
replaced by an upstream maintainer, so `v8.2.10` alone is not treated as an
immutable identity: the full commit, exact byte counts, and SHA-256 digests
below are the acceptance evidence.

Repository: `https://github.com/fastfloat/fast_float`

Release page: `https://github.com/fastfloat/fast_float/releases/tag/v8.2.10`

Release asset: `https://github.com/fastfloat/fast_float/releases/download/v8.2.10/fast_float.h`

## Retrieved file list and hashes

| Vendored path | Upstream path | Retrieval URL | SHA-256 |
| --- | --- | --- | --- |
| `vendor/fast-float/fast_float.h` | v8.2.10 release asset `fast_float.h` | `https://github.com/fastfloat/fast_float/releases/download/v8.2.10/fast_float.h` | `cd327808931bcd2db3a50900526d9f8fae349acc094af02e7b03d180360ea107` |
| `vendor/fast-float/LICENSE-MIT` | `LICENSE-MIT` | `https://raw.githubusercontent.com/fastfloat/fast_float/34164f547b7df3f5d794ff67e9f885c36819ebfc/LICENSE-MIT` | `e562f3f974ced7e69dd1db77b820b36bcf8f30377f1aa105723fba449c53c4e6` |
| `vendor/nlohmann-json/include/nlohmann/json.hpp` | `single_include/nlohmann/json.hpp` | `https://raw.githubusercontent.com/nlohmann/json/55f93686c01528224f448c19128836e7df245f72/single_include/nlohmann/json.hpp` | `aaf127c04cb31c406e5b04a63f1ae89369fccde6d8fa7cdda1ed4f32dfc5de63` |
| `vendor/nlohmann-json/LICENSE.MIT` | `LICENSE.MIT` | `https://raw.githubusercontent.com/nlohmann/json/55f93686c01528224f448c19128836e7df245f72/LICENSE.MIT` | `46a65cffd1ea955132d95a8dd921640714a8d6b537d2e4e482d31145ae95b603` |
| `vendor/ryu/ryu/d2s.c` | `ryu/d2s.c` | `https://raw.githubusercontent.com/ulfjack/ryu/72e18e8d14d4392a4a3261f37cde248e4fbedbec/ryu/d2s.c` | `7064fa597c87390ee90409cd40fec07bbbdb27985e83fd2a8e0a997ea61ebb45` |
| `vendor/ryu/ryu/d2s.h` | `ryu/d2s.h` | `https://raw.githubusercontent.com/ulfjack/ryu/72e18e8d14d4392a4a3261f37cde248e4fbedbec/ryu/d2s.h` | `a8c001069d5bbe38e6c26f949ae523d4d2bb42bb72e1663ae2771b237336bab6` |
| `vendor/ryu/ryu/ryu.h` | `ryu/ryu.h` | `https://raw.githubusercontent.com/ulfjack/ryu/72e18e8d14d4392a4a3261f37cde248e4fbedbec/ryu/ryu.h` | `82b553031ae983ecaaf159da7a71926e869f172aa0b453d3e899bd1c1d66eb55` |
| `vendor/ryu/ryu/common.h` | `ryu/common.h` | `https://raw.githubusercontent.com/ulfjack/ryu/72e18e8d14d4392a4a3261f37cde248e4fbedbec/ryu/common.h` | `9545485fb2ed7f3c5d2e51353679ff011e5758ba0636552fbdae896131be2a06` |
| `vendor/ryu/ryu/digit_table.h` | `ryu/digit_table.h` | `https://raw.githubusercontent.com/ulfjack/ryu/72e18e8d14d4392a4a3261f37cde248e4fbedbec/ryu/digit_table.h` | `8b782573abc0b8554d74163ae6c02f0beb5c30d1e63eaebdb0ddf2c98d817e01` |
| `vendor/ryu/ryu/d2s_intrinsics.h` | `ryu/d2s_intrinsics.h` | `https://raw.githubusercontent.com/ulfjack/ryu/72e18e8d14d4392a4a3261f37cde248e4fbedbec/ryu/d2s_intrinsics.h` | `c5127459404ed8b5b943701dff54316a5099dc4463d5d99c607f03e20c83653a` |
| `vendor/ryu/ryu/d2s_full_table.h` | `ryu/d2s_full_table.h` | `https://raw.githubusercontent.com/ulfjack/ryu/72e18e8d14d4392a4a3261f37cde248e4fbedbec/ryu/d2s_full_table.h` | `a3f4515459eca87e9f44e0ecd5e2b86ec9b6347e0f5fbb2f28432671193ff9af` |
| `vendor/ryu/LICENSE-Apache2` | `LICENSE-Apache2` | `https://raw.githubusercontent.com/ulfjack/ryu/72e18e8d14d4392a4a3261f37cde248e4fbedbec/LICENSE-Apache2` | `c71d239df91726fc519c6eb72d318ec65820627232b2f796219e87dcf35d0ab4` |
| `vendor/picosha2/picosha2.h` | `picosha2.h` | `https://raw.githubusercontent.com/okdshin/PicoSHA2/161cb3fc4170fa7a3eca9e582cebd27cc4d1fe29/picosha2.h` | `b13c180161ffac8d0adc81e033e493c409457c4d1258ab9781ac80579ba3bdd8` |
| `vendor/picosha2/LICENSE` | `LICENSE` | `https://raw.githubusercontent.com/okdshin/PicoSHA2/161cb3fc4170fa7a3eca9e582cebd27cc4d1fe29/LICENSE` | `6c30eb1f37554ec4199cb82a8c86d9e7a852da78a757832bebb03ac9ddc44ff1` |

## Selection rationale

### fast_float binary64 parser

The official v8.2.10 amalgamated header and the verbatim MIT license are
vendored from upstream revision
`34164f547b7df3f5d794ff67e9f885c36819ebfc`, retrieved on 2026-07-12.  The
selected files are exactly `fast_float.h` (177375 bytes) and `LICENSE-MIT`
(1079 bytes).  The MIT licensing option is selected.  A case-insensitive
`NOTICE*` scan of the upstream revision found no NOTICE file, so no NOTICE is
vendored.  This selection provides only fast_float's public parsing API; it
does not claim that Ryu supplies string-to-double conversion.

### nlohmann/json

The upstream v3.12.0 CMake metadata identifies the release as version 3.12.0.
The upstream single include header is the selected parser input.  Its MIT
license is copied verbatim.

### Ryu binary64 `d2s`

Upstream `ryu/BUILD` defines the `ryu` library with `d2s.c`, `d2s.h`,
`d2s_full_table.h`, `d2s_intrinsics.h`, `digit_table.h`, `common.h`, and
`ryu.h` (plus unrelated `f2s.c`).  This vendor set retains the complete
binary64 `d2s` source/header/data closure and excludes the unrelated
single-precision `f2s.c`, generic 128-bit, fixed-format, printf, Java, tests,
and fixtures.  `d2s_small_table.h` is also excluded: it is selected only by
the optional `RYU_OPTIMIZE_SIZE` build definition, which this leaf does not
set; the upstream BUILD-selected full table is vendored instead.

Ryu provides both `LICENSE-Apache2` and `LICENSE-Boost`.  This project selects
the upstream Apache License 2.0 option requested for XRA-161 and copies its
license verbatim.  A full-tree case-insensitive `NOTICE*` scan of the verified
upstream archive found no NOTICE file.  Apache-2.0 requires redistribution of
a NOTICE only when the upstream work includes one; therefore no NOTICE is
vendored.

### PicoSHA2

The upstream v1.0.1 header and its verbatim MIT license are vendored.  No
NOTICE file exists in the verified upstream archive, and MIT imposes no
separate NOTICE-file requirement.

## Reverification procedure

Run from the repository root after any transfer or checkout operation:

```sh
sha256sum --check <<'EOF'
cd327808931bcd2db3a50900526d9f8fae349acc094af02e7b03d180360ea107  tools/xra137/vendor/fast-float/fast_float.h
e562f3f974ced7e69dd1db77b820b36bcf8f30377f1aa105723fba449c53c4e6  tools/xra137/vendor/fast-float/LICENSE-MIT
aaf127c04cb31c406e5b04a63f1ae89369fccde6d8fa7cdda1ed4f32dfc5de63  tools/xra137/vendor/nlohmann-json/include/nlohmann/json.hpp
46a65cffd1ea955132d95a8dd921640714a8d6b537d2e4e482d31145ae95b603  tools/xra137/vendor/nlohmann-json/LICENSE.MIT
7064fa597c87390ee90409cd40fec07bbbdb27985e83fd2a8e0a997ea61ebb45  tools/xra137/vendor/ryu/ryu/d2s.c
a8c001069d5bbe38e6c26f949ae523d4d2bb42bb72e1663ae2771b237336bab6  tools/xra137/vendor/ryu/ryu/d2s.h
82b553031ae983ecaaf159da7a71926e869f172aa0b453d3e899bd1c1d66eb55  tools/xra137/vendor/ryu/ryu/ryu.h
9545485fb2ed7f3c5d2e51353679ff011e5758ba0636552fbdae896131be2a06  tools/xra137/vendor/ryu/ryu/common.h
8b782573abc0b8554d74163ae6c02f0beb5c30d1e63eaebdb0ddf2c98d817e01  tools/xra137/vendor/ryu/ryu/digit_table.h
c5127459404ed8b5b943701dff54316a5099dc4463d5d99c607f03e20c83653a  tools/xra137/vendor/ryu/ryu/d2s_intrinsics.h
a3f4515459eca87e9f44e0ecd5e2b86ec9b6347e0f5fbb2f28432671193ff9af  tools/xra137/vendor/ryu/ryu/d2s_full_table.h
c71d239df91726fc519c6eb72d318ec65820627232b2f796219e87dcf35d0ab4  tools/xra137/vendor/ryu/LICENSE-Apache2
b13c180161ffac8d0adc81e033e493c409457c4d1258ab9781ac80579ba3bdd8  tools/xra137/vendor/picosha2/picosha2.h
6c30eb1f37554ec4199cb82a8c86d9e7a852da78a757832bebb03ac9ddc44ff1  tools/xra137/vendor/picosha2/LICENSE
EOF
```

Every line must report `OK`; this mechanically recomputes every recorded
vendored-file digest and compares it with this document.
