# Documentation index

Every project doc gets exactly one one-line description here, per `AGENTS.md`.
At bootstrap this tree contains the root `README.md` (the front door) and one
record document; the other readable docs (`docs/development.md`,
`docs/project_status.md`) and the remaining record docs are planned and do not
exist yet.

| Doc | What it is |
|---|---|
| [README.md](../README.md) | The front door: what av2vk is, where it stands today, and how to build and test it. |
| [cuda_toolchain_compatibility_2026-12-27.md](cuda_toolchain_compatibility_2026-12-27.md) | Historical: evidence-based investigation of CUDA 12.9 vs CUDA 13.x, preceding the owner's 2026-12-27 decision to target Vulkan. It records what CUDA the project actually used (none), measured CUDA 12.9.41 runtime/driver probes on the RTX 3090, documented CUDA 13.x differences, and whether CUDA 13+ was a technical dependency or a chosen minimum toolchain. The current GPU API target is Vulkan compute (see `AGENTS.md` sections 1 and 9). |
