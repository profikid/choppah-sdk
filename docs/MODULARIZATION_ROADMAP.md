# Modularization roadmap

The authoritative current-state audit and execution sequence now lives in [FINAL_REFACTOR_PLAN.md](FINAL_REFACTOR_PLAN.md).

This file is retained as a stable documentation entry point. Earlier versions described the initial 0.2.x architecture (single process-global engine, one package target and an unintroduced context API). Those statements are historical and no longer describe the repository.

The current SDK already provides caller-owned playback and FX contexts, independently linkable utility targets, and a context-only engine build. The migration facade and duplicate CMake engine target still exist temporarily. The final target is one explicit-context engine with no legacy singleton APIs or default state.

See the linked plan for:
- the actual current playback and FX decomposition status;
- the required context-only end state;
- the remaining playback and FX workstreams;
- FM-1 and CHOPPAH Boy migration boundaries;
- host, sanitizer, AArch64 and PI32V2 validation gates.
