# Documentation and SDK versioning

The SDK package version is declared by the root CMake project. A release tag uses the form
`sdk-vX.Y.Z`; previews use `sdk-vX.Y.Z-preview.N`.

Every tag points to an immutable source tree that includes the documentation for that exact SDK version.
Use the matching tag when linking a guide from a firmware/device release; do not link a historical release
to the moving `main` branch.

Examples:

- Latest development docs: [main/docs](https://github.com/profikid/choppah-sdk/tree/main/docs)
- Versioned docs: [sdk-v0.3.0/docs](https://github.com/profikid/choppah-sdk/tree/sdk-v0.3.0/docs)
- Versioned public headers: [sdk-v0.3.0/include](https://github.com/profikid/choppah-sdk/tree/sdk-v0.3.0/include)

Each consuming firmware/device release should record the exact SDK tag or immutable commit it was built
and validated against. The Hub's Developer Corner may link to the latest docs, but a release note or
reproducibility record must always use the pinned tag/commit.

The generated [public API reference](API_REFERENCE.md) indexes the current public headers. Its generator
runs in CI with `--check`, so adding or removing a public header without updating the generated index fails
the build.
