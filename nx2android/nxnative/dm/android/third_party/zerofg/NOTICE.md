# ZeroFG — attribution and local changes

ZeroFG — frame generation for mobile GPUs
https://github.com/hy300leosquizz-ctrl/ZeroFG
Copyright 2026 hy300leosquizz and the ZeroFG contributors
Version: 1.2.2 (commit 7f77749)
Used under: Apache-2.0
Local changes: vendor copy of the Orion Emu fork's ZeroFG 1.2.2 sources, whose
engine files carry the "modified for Orion Emu" Vulkan 1.1 support changes
(barrier translation in `src/vulkan_dispatch.h` and the capability floors in
`src/zerofg.cc`, `src/rc7/rc7_context.cc`, `src/df/df_context.cc`). No other
changes were made to the files in this directory; the Burnout Paradise
Remastered Android port's frame-generation glue and pacing live outside this
directory (`gfx_vk_fg.c`, `gfx_vk_fg_zerofg.cpp`).

License: Apache-2.0 (`LICENSE`) or GPL-2.0-or-later (`LICENSE-GPL-2.0`), at your
option; this port uses it under Apache-2.0. See `ATTRIBUTION.md` from ZeroFG.

The engine and the presenter have no Xenia code, so no Xenia license applies.
