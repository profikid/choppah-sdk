# Source provenance

The engine source and public headers in this repository are staged from:

- Repository: `profikid/Choppah-core` (private implementation monorepo)
- Reviewed baseline: Core main after PR #27, commit `4159a1f4f45025c85016896beed88f134d82691e144aae141acf53e8960cb344`
- Package foundation: Core PR #26, including the install/export CMake package and clean external consumer smoke test.

The five engine implementation units and five public engine headers are the reviewed C99 engine surface. The SDK repository deliberately excludes FM-1 product/UI code, FM-1 adapter code, SDL2 application code, samples and private tooling.

License: MPL-2.0, copied from the Core repository. Individual source files retain their SPDX license headers. No third-party sample/audio assets are included.

Before a stable 1.0 release, repeat provenance and license review against the exact source commit being tagged and record the source commit in the release manifest.
