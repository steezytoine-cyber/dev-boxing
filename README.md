# BOXING DEV

Offline Unreal Engine sparring drill. The gym and both fighters appear when play
starts. You control the blue gloves. The red corner cycles through a jab,
a one-two and a rear straight to the body.

## Run locally

Use Unreal Engine 5.5 with a compatible full Xcode installation on macOS.
Open BoxingDev.uproject, build the BoxingDevEditor module if prompted, and choose
Play in the editor. The startup level is empty until play starts.

For the current Intel Mac tester, build BoxingDevEditor and run this from
the project directory to launch a small game window. Quit with Command-Q.

```sh
"/Users/Shared/Epic Games/UE_5.5/Engine/Binaries/Mac/UnrealEditor.app/Contents/MacOS/UnrealEditor" "$PWD/BoxingDev.uproject" -game -windowed -ResX=960 -ResY=540 -nosplash -NoLiveCoding
```

The separate `./play-boxing` shortcut launches the last packaged copy under
`Saved/Packaged`. It can be older than the tester. Run `./play-boxing --refresh`
to rebuild, package and launch that copy.

### Phase 2 combat gym

Run `./Scripts/movement-mac --combat` for the current build with live frame logging
in Saved/Logs/Combat.log. Use Command-Q to exit. On Windows launch the built
editor with the project and `-game -BoxingPerf`. The ordinary gym now runs the
combat drill. The original 30 input mappings and 45 ms uppercut window remain.

1. Press D-pad Up or P for a fixed partner. Tap Square, then Triangle to try a
   one-two. Back out and try a jab, straight and uppercut at the same distance.
   A centered stationary blue jab has a nominal 117 cm limit between fighter
   origins. Red has 3 cm more reach. Lean, angle and reaction change contact.
2. Tap Triangle and immediately press R2 during startup to feint a straight
   (J then F). Try a jab as the glove returns. A fresh guard press cancels
   before commitment only. Holding R2 first still lets you punch from guard.
   A buffered combination stays committed. A feint spends the punch cost.
3. Catch the incoming jab by pressing R2 just before it meets the gloves.
   A fully raised guard during the first 160 ms can parry. Counter after the
   final punch. Hold L1 with R2 for low guard. Release R2 between exchanges
   to regain guard endurance. A weak block costs balance and stamina.
4. Slip with the right stick. Quickly reverse from one full vertical stick
   direction to the other to roll. Your head can still be hit during a roll.
5. Compare the same straight planted and mid-step. The top left shows stamina,
   guard and balance. Clean or glancing impacts show a relative 0–100 force
   score. A missed swing costs balance. Pause between combinations to refuel.

### Movement gym

Run `./Scripts/movement-mac` after building the editor module. This starts a
960 × 540 window with a partner who holds guard and never throws. The same
drill runs on Windows by adding `-BoxingMovement -BoxingPerf` to the editor's
`-game` command. The regular gym keeps its scripted exchanges.

1. With **FOOTWORK / FIXED** displayed, tap sideways, hold a diagonal,
   reverse it and release. Check that the supporting shoe stays still and
   the knees bend as the hips travel over the feet.
2. Circle in both directions. Throw a jab during a step and lean as the hand
   recovers. The planted foot can pivot on the ball during a committed punch.
3. Switch stance with D-pad Down or V. Repeat, then use D-pad Up or P to
   track a moving partner. Check whether a short correction feels too long.

Press Command-Q to exit. The Mac launcher writes `Saved/Logs/Movement.log`.
After 15 seconds, each ten-second sample reports frame timing and the number
of frames in focus. Pose time covers both fighters inside game-thread time.
GPU time of -1 means no sample was available. Keep the window in front.

For Windows, install Unreal Engine 5.5.4 and Visual Studio 2022 with the
**Game development with C++** workload and a Windows SDK. Clone this private
repository using your GitHub account, open `BoxingDev.uproject`, build the
project module if prompted, and select **Play**. For a standalone Windows build,
use **Platforms → Windows → Package Project** from the Windows editor.

| Action | DualSense | Keyboard |
| --- | --- | --- |
| Step around the ring | Left stick | WASD |
| Lean and return to neutral | Right stick | Arrow keys |
| 1 · Jab | Square | Space |
| 2 · Rear straight | Triangle | J |
| 3 · Lead hook | X (Cross) | K |
| 4 · Rear hook | Circle | L |
| 5 · Lead uppercut | Square + X together | U |
| 6 · Rear uppercut | Triangle + Circle together | I |
| Body shot | Hold L1 with any punch | Hold left Shift |
| One-two | Square then Triangle | Space then J |
| Switch stance | D-pad Down | V |
| Switch between moving and fixed partner | D-pad Up | P |
| High guard | Hold R2 | Hold F |
| Body guard | Hold L1 + R2 | Hold left Shift + F |

In orthodox, 1, 3 and 5 use the left hand. In southpaw, those punches use
the right hand. The rear hand throws 2, 4 and 6 in either stance. Step,
release the stick and switch after a punch. Watch the old lead foot step
back and the new lead foot come forward. Repeat the same combination and
check the hand and target in the hit cue.

Press both uppercut buttons together. Either order works when the presses
overlap within 45 milliseconds. Hooks and uppercuts have shorter reach, so
step in if you miss. Hold L1 as you start each punch you want to aim at
the body. For a head-to-body one-two, tap Square, then hold L1 and tap
Triangle. The hit cue shows where the last punch landed.

## Rear straight and one-two

From the starting distance, tap Triangle. Watch the back heel lift and the
lead glove tuck in as the rear shoulder turns forward. Give the boxer time
to recover. The straight takes a little longer than the jab.

Tap Square then Triangle in quick succession. You can press Triangle while the
jab is still going out. The rear shoulder starts driving forward while
the jab returns. **ONE-TWO LANDED** means both punches connected. Getting
caught between punches breaks the combination.

Next try a **2–3–6**. Tap Triangle. As the straight comes back, hold L1
and tap X for a body hook. Release L1 and press Triangle + Circle together
as the hook comes back. Watch the rear uppercut rise toward the head.
Switch stance and repeat. The hands should reverse while the buttons stay
the same. A follow-up uses the other hand and only one can be queued at a time.

## Distance and footwork

**Moving partner** starts by default. Red closes space, circles between
exchanges and steps back on reset. Watch the red boots plant before the
punch. A slip buys a short opening before the partner moves again.
Back away and let red close the gap, then step to the side during the tell.
Near the ropes, the partner tries to turn back toward open space.

Press D-pad Up or P for **Fixed partner**. Red stops at the current position
and continues throwing from there when in range. Use this to compare the
same punch from both stances. Switch back to resume footwork.

Start with a short left-stick tap, then hold it to take several steps. Watch
the support boot stay planted as the other foot moves. Forward steps build
more speed than retreats or sidesteps. Release the stick to settle into guard.

Try a sidestep, then repeat it while tapping Square. The boxer carries some
momentum into the jab, commits to the starting direction through extension,
and regains steering as the hand comes back. The right stick still controls
the upper body independently. The ringside camera follows the midpoint and
pulls back as the gap opens.

## Verified Mac checkpoints

Run `Scripts/checkpoint-mac "Phase N - milestone title" path/to/file ...`
from the repository root with each changed project file listed explicitly.
The script uses a temporary Git index. Its default mode cleans and rebuilds
the project module, runs sparring automation, then checks a small window.
It commits the reviewed paths and pushes to the matching private branch
(`main` or `codex/phase-*`) only after those checks succeed.
The script prints its log directory. Compare the remote revision before
retrying an interrupted push.

For an intermediate art checkpoint, put `--portrait` before the title.
This mode builds incrementally and requires all six static screenshots.
On `codex/phase-02-combat`, use `--combat` for all three suites and a timed combat launch.
On `codex/phase-01-movement`, use `--movement` before the title for an
incremental build, input-file integrity check, both movement and sparring
tests, and a timed launch in the movement gym.

The pawn builds its Enhanced Input context from `Config/DefaultInput.ini`.
Keep the existing button pairs together when extending the context. The
automation suite exercises synthetic input. Check simultaneous presses and
trigger feel separately on a physical DualSense.

## Boxer art

Both fighters use a continuous upper body from scalp to waist and wrists.
The existing 24-bone rig drives the body and anatomical legs. Each pair
of shorts hangs from the waistband and follows the thighs. Blue wears
compression half-tights underneath. The boot shafts flex with the shins
while the soles follow the original toe pivots. Both heads use sculpted
eyelids. Blue's close fade follows the scalp surface. Red has tapered
locks along the swept hair and beard. Hair moves with the skull.
Facial expressions and strand simulation are still future work.

Blue uses the color, normal and specular maps from Mindfront's
`skin_male_african_middleage` in the [CC0 MakeHuman skins02 pack](https://static.makehumancommunity.org/assets/assetpacks/skins02.html).
The material blends these maps with the eyes, crop and compression fabric
using vertex alpha. Red retains the previous vertex shading for comparison.
Install Git LFS and run `git lfs pull` after cloning to fetch the materials
and textures before launching Unreal.

Append `-BoxingPortrait` to the Mac tester command for a static art review
with the drill and HUD paused. The camera starts at ringside, then moves
to the blue and red fighters in turn. The gloves lower for the close-ups.
The last view shows both fighters from waist to floor. Capture frames
16, 35, 55, 75, 95 and 115 for the six views.

The two [fighter meshes](Content/Boxers) are adapted from the MakeHuman
Community's [HM08 base](https://github.com/makehumancommunity/makehuman/tree/master/makehuman/data/3dobjs),
[male proportion targets](https://github.com/makehumancommunity/makehuman/tree/master/makehuman/data/targets/macrodetails)
and [default weights](https://github.com/makehumancommunity/makehuman/blob/master/makehuman/data/rigs/default_weights.mhw).
The base assets are [CC0](https://static.makehumancommunity.org/about/license.html).
The source files credit Data Collection AB, Joel Palmius and Jonas Hauquier.
Only the fitted mesh data is needed at runtime. No third-party character
generator or network connection is required.

The plain-text `.boxer` files start with a format tag, vertex count,
triangle count, upper-body vertex count and four XYZ anchors for the head,
shoulder, elbow and wrist. Upper-body vertices store a rest position in
centimeters, head, arm and forearm weights and linear RGB bytes. BXR3 adds a highlight
byte (0 suppresses sheen, 255 preserves the original skin finish). The
loader also accepts BXR2 files, which omit this last byte. Leg rows
contain a local cross-section offset, negative distance from the hip,
side (0 for left, 1 for right), two reserved zeros and linear RGB bytes.
BXR4 uses a skin blend byte and U,V coordinates after RGB for both upper and
leg rows. The triangles use zero-based indices in Unreal winding order.
BXR4 then stores a seam count and pairs of source and duplicate vertex
indices. Duplicates share lighting normals while preserving distinct UVs.

## Reading contact

Try a single jab, a straight, then a hook from each side. The jab has a
shorter recoil than a clean straight. Each hook turns the head away from
the striking hand, while an uppercut lifts the chin. Hold L1 to compare
the same punches downstairs. Look for the knees and torso to fold, then
settle back into stance. A glancing touch gives a smaller reaction than
contact through the center of the target. A miss leaves the partner in guard.

The head you see is the target for the next punch. The short recoil blends
with the current lean and has no effect on the input layout or the counter
window. The reaction represents movement only. There is no damage meter yet.

## Guard, slip and counter

1. On the first jab, hold R2 until **BLOCKED HIGH** appears. Your gloves
   must come up before the punch reaches you. The stance panel shows the
   guard level once it is ready.
2. Hold R2 through both punches of **ONE-TWO**. Try slipping both on the
   next cycle. The first miss alone gives no counter window.
3. On **BODY SHOT**, keep R2 down and hold L1 to lower the gloves.
   Release L1 to cover your head again. Switching levels takes about a
   tenth of a second. High guard leaves the body open and vice versa.

Throwing a punch opens the guard. Keep R2 held to cover again after
recovery. L1 still sets the target of your own punches. A blocked shot
lets you punch back normally. The counter bonus requires a miss.

Start in range. Watch the red lead glove rise. On **SLIP**, push the right stick
up or down to take your head off the line. On **COUNTER NOW**, release the stick
and throw a punch in range. A green flash on the partner's waistband confirms the counter
landed. Gold means an ordinary punch landed. A red flash on your waistband
means the partner caught you.

The partner starts an exchange every 2.5 seconds while in range. A miss
on the last punch gives you 0.65 seconds to start a single counter. Stepping away can beat the jab, but you
still need to be close enough to land your reply. Step back in to resume.

The standalone Mac game caps the frame rate at 30 FPS to reduce load during local practice.
To measure live play, append `-BoxingPerf` to the tester command. After a
15-second warmup the game logs average FPS and median and 95th percentile
frame times over consecutive 10-second intervals. Keep the game in the
foreground for a representative reading.

Unreal package extensions are assigned to Git LFS. Run `git lfs install` before
adding binary assets.

## Verification

The test `BoxingDev.Sparring.JabAndCounter` checks movement,
foot planting, rear-foot pivot, six punches to both targets, uppercut button
pairs, one-two contact and counter timing at simulated frame rates of 15, 30,
60 and 120 FPS. The test checks for overstretched skin in both stances, then
exercises approach, circling, planting, counter timing and retreat. Its motion
log reports time from the first input to each contact, sampled overlap of
the returning jab and starting straight, and maximum glove travel per frame.
These are simulation measurements. Use the controller drill above to judge
how the transitions feel. The Windows build has yet to be tested.
