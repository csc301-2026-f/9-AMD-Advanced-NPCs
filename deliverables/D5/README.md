# D5 recorded walkthrough

The slides for the D5 video: [index.html](index.html). Open it in a browser (no server needed); arrow keys move,
**F** is fullscreen, **N** shows each slide's notes and narration budget, **O** is the overview.

The video is recorded, not presented live, and must stay **under 10 minutes**. The audience is a
non-technical viewer (an executive or a potential customer): show what the product does and why it helps,
not how it's built.

## Story

1. **Introduction (Jace, 2:00):** who AMD is, what Schola does, the four problems it has, and the four
   building blocks we added.
2. **One section per problem**, in the same order, each owned by its subteam: a divider naming the problem
   and the solution, then what changes, a demo, and everyday situations including errors.
3. **Closing (0:30):** where to get it and where the guides are.

| Part | Slides | Budget | Owner | Status |
| --- | --- | ---: | --- | --- |
| Introduction | [title](index.html#title), [partner](index.html#partner), [how Schola works](index.html#how-schola-works), [four problems](index.html#problems), [our solution](index.html#our-solution) | 2:00 | Jace | Done |
| 1 · Adaptive NPCs | [divider](index.html#adaptive), [what changes](index.html#adaptive-change), [demo](index.html#adaptive-demo), [how a developer uses it](index.html#adaptive-use), [everyday situations](index.html#adaptive-scenarios), [does it adapt?](index.html#adaptive-proof) | 2:05 | Adaptive | Needs the demo clip |
| 2 · Background NPCs | [divider](index.html#background), [what changes](index.html#background-solution), [demo](index.html#background-demo), [everyday situations](index.html#background-scenarios) | 1:45 | Background | Slots |
| 3 · Shared Policy NPCs | [divider](index.html#shared), [what it does](index.html#shared-how), [five designs](index.html#shared-designs), [benchmark results](index.html#shared-results), [how it is built](index.html#shared-build), [demo](index.html#shared-demo), [everyday situations](index.html#shared-scenarios) | 2:00 | Shared Policy | Done. The clip is trimmed in the page (see [assets](assets/README.md)) |
| 4 · Event NPCs | [divider](index.html#event), [demo](index.html#event-demo), [everyday situations](index.html#event-scenarios) | 1:15 | Event | Slots |
| Closing | [getting started](index.html#get-it), [thank you](index.html#thanks) | 0:30 | Team | Done |
| **Total** | 27 slides | **9:35** | | |

## Filling in your section

Replace each dashed slot with your content, keeping its `id` and its `data-time` budget. Reuse the layouts
from the Adaptive section rather than inventing new ones:

| Need | Copy from | Class |
| --- | --- | --- |
| Before and after | [Adaptive: what changes](index.html#adaptive-change) | `before-after` |
| A recorded clip with timed captions | [Adaptive: demo](index.html#adaptive-demo) | `clip-layout`, `clip`, `clip-steps` |
| Three steps for the user | [Adaptive: how a developer uses it](index.html#adaptive-use) | `use-steps` |
| "What happens when…" | [Adaptive: everyday situations](index.html#adaptive-scenarios) | `comparison-table scenario-table` |

Put clips in [assets/](assets/README.md). A missing clip shows a labelled placeholder, so the deck never breaks.
Section-specific styles go in `d5.css`; leave `styles.css` (shared with D4) alone.

## Checklist from the D5 rubric

- [ ] Under 10 minutes. Intro 1–2 minutes, demo sections 5–7 minutes in total.
- [ ] Every section is from the user's side: what they do and what they get, not which classes we wrote.
      No class names outside the "Our solution" slide.
- [ ] Only what works today. No future features, and no mention of deliverables, user stories or sprints.
- [ ] Each section shows a common scenario and an error case.
- [ ] Realistic data in every demo (CampusCrowd's campus, Lyra's bots, the chase demo); no "test" or "abc".
- [ ] The intro covers the partner, the problem, the solution, the users, and where AMD's Schola ends and
      our work starts.
- [ ] Upload the video as **unlisted on YouTube** and check it plays while signed out (5% penalty otherwise).
- [ ] Link the video in the main README, with a permission line: `Permission: Athena sample` plus the
      partner's and every member's consent, or `Permission: Teaching team only`.
