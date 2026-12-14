# Context-only engine build

The SDK exports two engine libraries:

- `choppah::engine` includes the legacy single-instance `brk_*` / `brk_fx_*` compatibility API and its default playback and FX instances.
- `choppah::engine_context_only` includes the same playback and FX implementation but omits the compatibility facade translation units and both default-instance state graphs.

Use the context-only target for native multi-instance applications and device ports:

```cmake
find_package(ChoppahSDK CONFIG REQUIRED)
target_link_libraries(my_app PRIVATE choppah::engine_context_only)
```

Allocate one playback context and one FX context using the public size/init functions. Pair them for rendering and route all controls, status reads, event reads and FX processing through their respective `*_ctx` entry points. The application owns aligned context storage, external DUB/pad work buffers, PCM/sample lifetimes and device I/O.

The context-only target deliberately does not provide definitions for legacy default-instance entry points. Calls to those APIs fail at link time rather than silently reaching a hidden singleton. The normal `choppah::engine` target remains available during downstream migrations; it is not the preferred target for new integrations.

The SDK's context isolation test suite remains the behavioral gate. `choppah_sdk_context_only_smoke` additionally proves that a consumer can initialize and render paired playback/FX contexts using the no-legacy target.
