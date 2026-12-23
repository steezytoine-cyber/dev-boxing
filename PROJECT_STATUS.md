# BOXING DEV · Phase 2 combat and defense

**Conditional pending a live combat test.** Phase 1 was accepted for feel at
[67c0c4e](https://github.com/steezytoine-cyber/dev-boxing/commit/67c0c4e3ed389954ab1b6cee6094e0c0c903f76b).
The owner flagged pivot animation realism for later polish. Keep the travel
response and button layout. Phase 3 needs explicit approval.

- See the [combat drill](README.md#phase-2-combat-gym). Use the existing fighters
  and scripted partner. No new art, paid tools, input actions or plugins.
- BoxingCombat defines six relative-hand shot profiles, resource recovery and
  a bounded impact calculation. The rig and endpoint share arm lengths.
  Head and body sweeps still use simplified 19/23 cm combined contact radii.
  Impact uses procedural extension for rotation and weight transfer. The
  force score is for tuning and has no physical units.
- Early R2 feints, rapid slip reversal, timed guard, guard fatigue and partial
  catches use existing controls. The brief impact pause affects only the
  receiving pose. Recovery clocks and the one-shot buffer continue.
- The initial long sequence exposed delayed follow-ups at low stamina.
  Fresh cadence tests now start each reference combo with restored resources.
  The separate exhausted 2-3-6 test keeps the same button times and requires
  exactly three impacts plus recovery. The opposite-hand buffer opens up to
  70 ms earlier at exhaustion. Strike clocks still slow down.
- Review the automated evidence in the combat commit body on
  codex/phase-02-combat. Confirm jab reach, feint intent, guard timing,
  exhausted recovery and transition quality by hand. Frame pacing on this
  Intel Mac varies with CPU limits. Windows, Apple Silicon and physical
  input latency remain unmeasured. No authored animation, long-term damage,
  clinching, tactical AI, audio or graphical overhaul in this checkpoint.

## Phase 1 movement and animation (historical)

## Movement checkpoint

- The local figure experiment is parked in the named pre-phase-1 Git stash and backed up with its fitted mesh candidates in the ignored Saved/Phase0-Figure directory on this Mac. Keep it separate from movement work. The source on this branch uses the reviewed base meshes.
- The pre-change local binary measured 29.9 FPS at 960 × 540 over 300 frames after warmup (median 33.3 ms, p95 33.4 ms). CPU limits were 100% when sampled. Focus was interrupted by a system prompt. This sample and the constrained Phase 0 sample have different operating conditions.
- FBoxingFootwork separates travel response and world-space foot targets from rendering. Faster strides shorten swing time. New targets track changes in direction. The pelvis follows ankle placement and upper-body punches retain their toe pivots. Guard changes, turns, stance changes and step recovery remain procedural. No authored animation or motion-capture assets were added.
- Use [the movement drill](README.md#movement-gym) for the physical acceptance test. Check quick taps, diagonals, abrupt reversals, circling, moving jabs, stance changes and whether the support foot stays put. Report the direction, stance and partner setting when a step feels off. Simulated first lift is measured from movement intent and excludes physical device and display latency.
- The development branch is codex/phase-01-movement. Its verified movement checkpoint records test and rendering metrics in the commit body. The test checks both stances, eight directions plus two arcs, a heading wrap and release. A separate pawn test checks the rendered skeleton's support toe and the existing contact/guard suite. Human perception and timings on other hardware remain unverified.

## Phase 0 findings at audit time

Main at `73b02dd9abf93a429a68abb4b0cea642166fb209` is the last verified portrait checkpoint. The older Enhanced Input checkpoint is `7ebaff1`. The working copy also contains pre-audit, uncommitted edits in BoxerRig.cpp and BoxerSurface.cpp (pose, shoulder spacing, light, torso scaling and a conditional red material). They remain outside the audit commit. Local fitted mesh experiments are outside Content. The current red file is BXR3, so the pending BXR4 red material path is inactive. Review code and both corresponding meshes together before promoting this experiment.

The host is a MacBookPro15,1, Intel i7-8750H (6 cores, 12 threads), 16 GiB RAM, Radeon Pro 555X with 4 GiB VRAM, macOS 15.7.7, Xcode 16.4 and Unreal 5.5.4 (40574608). Metal initializes. No Apple Silicon or Windows results can be inferred. The package launcher targets x86_64 and opens a previously cooked snapshot by default. Use the editor binary in game mode for the current working copy.

## Architecture and assets

| Area | Reuse | Gaps and constraints |
| --- | --- | --- |
| Runtime | One BoxingDev C++ module. Enhanced Input and Procedural Mesh Component. Engine Entry map, ABoxingGymMode and generated ring in BoxingGymEnvironment.cpp. | No project map or gameplay Blueprints. The gym already gives an isolated drill. No locker room to remove. |
| Control and movement | ABoxingFighter owns both sides of the drill. World-space steps, acceleration, opponent spacing, radial lean, queued stance switch and foot planting. | BoxingGymMode.cpp also owns AI, contact, camera, telemetry and HUD. Separate intent, simulation and presentation incrementally. Simulation slices at 1/60 s and clamps elapsed time to 250 ms. Long frames can discard time. |
| Combat | Six punch families, head/body selection, uppercut chords, one queued follow-up, overlapping one-two, moving targets, guard interception, counter cues and directional reactions. | Hardcoded paths and common target radii (19 cm head, 23 cm torso). Segment checks and a connection flag limit repeats. Visual mesh collision is disabled. No calibrated individual reach, full hurt regions, damage, energy, feints, parry, rolls, clinch or push. No custom physics configuration found. |
| Fighters | BoxerSkeleton.h defines a procedural 24-bone hierarchy. BoxerRig.cpp solves limbs and equipment. BoxerSurface.cpp deforms the skin and updates normals. Blue BXR4 has 28,542 vertices and 55,874 triangles. Red BXR3 has 45,070 and 79,708. | CPU mesh updates, unequal material paths and fixed anchors require profiling. No imported skeletal meshes, authored clips, Montages, Blend Spaces, Control Rig assets, retarget sets or LOD chain. |
| Art | Content/FighterArt contains two materials and three blue skin maps (color, normal, specular). All five assets are managed by Git LFS. Two text meshes ship as UFS. See README for attribution. | Red uses vertex shading. The owner flagged excessive bulk, small-looking heads, uneven faces and hair. The earlier shoulder estimate included arms. Compare shoulder landmarks in matched poses. Neither fighter has visual approval. |
| Presentation | One tracking camera with rope clipping control, six static review angles, diagnostic HUD, optional frame statistics. TAA, dynamic GI and reflections off, Nanite and virtual shadow maps off. | No selectable gameplay angles, saved preferences, scalable profiles, broadcast clock, audio library, sweat, damage materials or simulated clothing. |
| Opponent and modes | Moving or fixed partner, jab, one-two, body attack, retreat and circling. | Scripted pattern. No tactical archetypes, scoring, six-round lifecycle, sanctioned arena or training station logic. Bags are scenery. |

## Locked controls

[DefaultInput.ini](Config/DefaultInput.ini) supplies 12 axis bindings and 18 action bindings to the runtime Enhanced Input context. The file matches main. The stick dead zones are applied in code (18% movement and 22% lean). The lead side reverses with stance.

| Action | DualSense | Keyboard |
| --- | --- | --- |
| Step horizontally / vertically | Left stick X / Y | D positive, A negative / W positive, S negative |
| Lean horizontally / vertically | Right stick X / Y | Right positive, Left negative / Up positive, Down negative |
| 1 jab / 2 rear straight | Square / Triangle | Space / J |
| 3 lead hook / 4 rear hook | Cross / Circle | K / L |
| 5 lead uppercut / 6 rear uppercut | Square + Cross / Triangle + Circle | U / I |
| Body modifier | Hold L1 | Hold Left Shift |
| High guard / body guard | R2 / L1 + R2 | F / Left Shift + F |
| Switch stance / toggle moving partner | D-pad Down / Up | V / P |

Same-hand pairs overlap within a 45 ms simulation window in either order. Releasing the first button commits it. Square then Triangle is a one-two. Cross already throws a lead hook. A mitt parry or camera shortcut needs a separately approved binding. Test chord recognition at low frame rates before changing the timing.

## Risks and order of work

1. **Critical · frame pacing.** Recheck under normal CPU limits and confirmed foreground focus. Capture game, draw and GPU times with Stat Unit and an Unreal Insights trace. Separate mesh deformation, rendering and background throttling. The existing 30 FPS cap precludes a 60 FPS acceptance test. Preserve the cap until the Mac can sustain a controlled comparison. Budget 33.3 ms at 30 and 16.7 ms at 60.
2. **High · responsiveness and coupling.** After approval, capture a repeatable movement baseline in the current gym. Split movement intent and foot targets from presentation behind the same input interface. Log input-to-step time, planted foot drift, heading changes, stance width and missed chords. Compare both stances, diagonals, reverse steps, stops, pivots and punches during steps. Stop for a live feel check.
3. **High · contact fairness.** Phase 2 should introduce shared fighter dimensions and punch profiles used by player and AI. Check just inside/outside reach, moving targets, blocks, interruptions, one hit per punch, off-balance recovery and stamina. Do not scale visible arms independently of reach.
4. **High · character quality.** For Phase 3, use two original, consistently textured skinned boxers with fitted eyes, hair, gear and deformation tests. Review neutral, guard and extension from front, side and ringside at matched focal length. Check silhouette, chin-to-chest clearance, shoulder compression, foot contact and glove alignment. Use the supplied references for form, movement and lighting. Budget one gym, two fighters, selectable cameras, representative impact sounds and cue-driven AI before expanding.
5. **Production dependencies.** Obtain or author compatible idle, eight-way start/loop/stop, pivot, switch, guard, slips, rolls, six head and body punches, recoveries and reactions for both stances. Verify root, feet, wrists and retargeting before choosing motion matching. Obtain cleared glove, step, breath, bell and gym recordings. No licensed commercial character or capture library assumed. Later gates cover tactical AI and bouts, training hub, presentation, then packaging and regression.

## Baseline evidence and limits

Phase 0 used the existing Intel Development editor module. The prior build log records a successful three-action incremental link in 96.56 seconds. No clean rebuild or fresh compilation was initiated. The working tree includes the two edits described above. These measurements are local evidence, not a reproducible benchmark of clean main.

- Metal game window, 960 × 540, two fighters and moving partner, drill HUD, sound disabled, no manual input. Engine initialization took 32.44 s including Entry map load of 0.329 s. Both mesh counts matched. The game registered 30 mappings, detected a DualSense and exited normally. A shader worker printed a directory lookup warning on stderr. No material compilation failure appeared in the game log.
- After 15 seconds of warmup, 486 frames over 111.18 s averaged **4.37 FPS**. Eleven intervals ranged from 4.0 to 7.5 FPS. Interval medians ranged from 122.0 to 264.2 ms and interval p95 from 253.8 to 296.9 ms. The final ten intervals stayed at 4.0–4.2 FPS.
- During the run, macOS reported CPU speed limit 24%, scheduler limit 40%, AC power at 100% and no recorded thermal warning. One process sample showed 66.5% CPU and 1.66 GiB resident. Foreground focus, GPU utilization, GPU frame time, peak memory and physical input latency were not measured. The cause of the slowdown remains unresolved. Do not tune combat from this sample.
- The owner previously liked the trigger timing and punch layout. No new hands-on test occurred. Automated simulation rates describe the test clock only.
- The existing BoxingDev.Sparring.JabAndCounter test passed and the queue exited successfully. In order at 15/30/60/120 simulated FPS, jab contact occurred at 133/133/117/125 ms, straight contact at 400/367/367/367 ms and overlap at 67 ms throughout. These match the previous input checkpoint log. Coverage includes synthetic bindings, both stances, guard, counter, planting and partner spacing. It does not establish smooth rendering or anatomical realism. Local evidence files are /private/tmp/boxing-audit0-live.log and /private/tmp/boxing-audit0-tests.log.

## Repeat the check

From the project root, with the current module already built, use one window at a time. Keep it in front, record power limits with `pmset -g therm`, wait 15 s plus at least three 10 s intervals, then press Command-Q. The log records each interval. The second command runs the headless test independently.

```zsh
editor="/Users/Shared/Epic Games/UE_5.5/Engine/Binaries/Mac/UnrealEditor.app/Contents/MacOS/UnrealEditor"
"$editor" "$PWD/BoxingDev.uproject" -game -windowed -ResX=960 -ResY=540 -NoSound -NoLiveCoding -BoxingPerf -abslog=/private/tmp/boxing-repeat-live.log
"$editor" "$PWD/BoxingDev.uproject" -game -unattended -NoSound -NoLiveCoding -nullrhi -ExecCmds="Automation RunTests BoxingDev.Sparring" -TestExit="Automation Test Queue Empty" -abslog=/private/tmp/boxing-repeat-tests.log
```

For the next approved live check, press D-pad Up for a fixed partner. Step diagonally and release, reverse direction, lean while stepping, switch stance from guard and repeat. Compare free steps with steps during a jab. Report foot sliding, wrong first foot, unwanted input inversion, delayed guard or a missed chord. No new binding is proposed.

## Checkpoint policy

Scripts/checkpoint-mac --movement verifies the locked input file and explicit staged tree, builds incrementally, runs Unreal automation and requires timed window evidence. It pushes only the current movement branch and checks the remote SHA. Use Git LFS for Unreal binaries. Editor autosave is local recovery only. Never force-push. Keep the historical Phase 0 evidence above separate from later measurements.
