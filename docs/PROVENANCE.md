# Provenance

The UI engine in this repository started as a hard fork of [RmlUi](https://github.com/mikke89/RmlUi) **6.2**
(commit `2230d1a6e8e0848ed87a5761e2a5160b2a175ba4`).

Since the layout redesign ([ADR 001](ADR_001_FIRST_PARTY_LAYOUT.md)), pp maintains the fork here, renamed (`Rml` to
`ui`) and restructured, and keeps changing it; it is still derived from RmlUi, and RmlUi's authors' work as well as pp's:

- Sources live under `include/ui/` and `src/`, in this repository's layout, beside code pp wrote.
- We do **not** preserve an upstream-shaped `rmlui/` tree for re-import.
- Useful upstream fixes may be cherry-picked; there is no expectation of merging full upstream releases.

License: MIT. `LICENSE` covers this repository's own work; the code that came from RmlUi stays under RmlUi's notice,
[RMLUI_LICENSE.txt](RMLUI_LICENSE.txt), kept as RmlUi wrote it, which must ship with it (RmlUi's source files carry
no per-file headers). [THIRD_PARTY_NOTICES.md](../THIRD_PARTY_NOTICES.md) has it with every other component's.
