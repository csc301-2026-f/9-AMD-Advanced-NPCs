# D5 clips

Recordings the slides play. Keep each clip 16:9, muted (narration is recorded over it), and trimmed to its
slide's budget. A missing file shows a labelled placeholder on its slide.

| File | Slide | Length | What to record |
| --- | --- | ---: | --- |
| `adaptive-chase-demo.mp4` | [Adaptive: demo](../index.html#adaptive-demo) | ~45 s | NativeLearning chase demo: the chaser catching a right-turn runner (key 4), freeze learning (L), switch to the corner runner (6), learning back on (L) as the catch rate recovers. Cut the waiting; keep the HUD's catch rate visible. |

| `../shared-policy/assets/lyra-shared-policy-demo.mp4` | [Shared Policy: demo](../index.html#shared-demo) | 45 s of a 61 s file | Lyra Starter Game, three bots: a patrol and a chase at once, the counter on the right flipping between 2/1 and 1/2, and "Shared Policy: 2 calls" against "Individual baseline: 3 calls". The slide plays seconds 16 to 61 (`data-start`, `data-end`) to skip the raw log drawer, and crops away the macOS menu bar and Dock with CSS, so the original file is unchanged. |

A clip can play only part of its file: add `data-start` and `data-end` (seconds) to its `<video>`. Other subteams: add your clips here and list them in this table.

Preview tip: open `index.html` by double-clicking it. If you serve the folder instead, use a server that supports HTTP Range requests (for example `npx http-server`); Python's `http.server` does not, and the browser then can't seek inside a clip.
