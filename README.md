# Macro Clearance Checker (Geode, GD 2.2081)

Loads a `.gdr2` macro recorded with Eclipse and measures how many frames of room every click and release has.

**Clearance total** for an input = 1 (the frame it is on) + frames it can move earlier + frames it can move later,
testing one input at a time with everything else unchanged.

## Use
1. Pause the level -> **Load Macro** (pick a `.gdr2`), then **Analyze**.
2. The level is simulated in the background (game stays responsive; real clicks are ignored while it runs).
3. When done it auto-plays the macro. The top-left list ticks up as each input happens
   (a total of 2 turns `2: 0` into `2: 1`; totals above *List max* are not counted).
   A coloured number is drawn over the player icon, in front of it, at each input. In dual mode it is always on player 1.
4. **Stop** ends playback. A CSV is saved to the mod's save folder after each analysis.

All tuning is in the mod's settings page (frames back/forward, step size, list max, which inputs/players, etc).

## Build / release
- Push to GitHub; `build.yml` builds the Windows `.geode` on every push (see the Actions tab).
- To publish a release: set `version` in `mod.json` (e.g. `v1.0.1`), commit, then
  `git tag v1.0.1 && git push origin v1.0.1`. The workflow attaches the `.geode` to a GitHub Release
  (the tag must match `mod.json`). Works in a private repo.
- Built against Geode **v5.11.2** (the SDK line for GD 2.2081; Geode v6 targets 2.2091). The version is pinned in `mod.json`.
- Change `id` / `developer` in `mod.json` if you want your own name on it.

## Limitations
- Classic (non-platformer) levels, 240 TPS macros only.
- Levels with random triggers may not replay identically (the mod reports "diverged"; try Exact mode).
- Analysis uses GD checkpoints as snapshots, so it can bump the level's attempt counter.
- "Pass" means surviving the verify horizon (or the player state re-matching the original run), not necessarily to the end of the level.

`tests/planner_test.cpp` tests the parser and maths off-game.
