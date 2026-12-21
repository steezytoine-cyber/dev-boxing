# BOXING DEV

Offline Unreal Engine sparring drill. The gym and both fighters appear when play
starts. You control the blue gloves. The red gloves throw one jab at a time.

## Run locally

Use Unreal Engine 5.5 with a compatible full Xcode installation on macOS.
Open BoxingDev.uproject, build the BoxingDevEditor module if prompted, and choose
Play in the editor. The startup level is empty until play starts.

On this Intel Mac, run `./play-boxing` from the project directory to start the
packaged game with the editor closed. Run `./play-boxing --refresh` after changes
to build, package and launch an updated copy. The generated app lives under
`Saved/Packaged` and can also be opened from Finder.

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
| 3 · Left hook | X (Cross) | K |
| 4 · Right hook | Circle | L |
| 5 · Left uppercut | Square + X together | U |
| 6 · Right uppercut | Triangle + Circle together | I |
| Body shot | Hold L1 with any punch | Hold left Shift |
| One-two | Square then Triangle | Space then J |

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
jab is still going out. The boxer brings the jab back quickly and throws
one straight. **ONE-TWO LANDED** means both punches connected. Getting
caught between punches breaks the combination.

## Footwork and jabs

Start with a short left-stick tap, then hold it to take several steps. Watch
the support boot stay planted as the other foot moves. Forward steps build
more speed than retreats or sidesteps. Release the stick to settle into guard.

Try a sidestep, then repeat it while tapping Square. The boxer carries some
momentum into the jab, commits to the starting direction through extension,
and regains steering as the hand comes back. The right stick still controls
the upper body independently. The ringside camera follows the midpoint and
pulls back as the gap opens.

Both corners share an original articulated training model generated in Unreal.
The limbs bend to reach the planted boots and the glove targets. The model is
an early movement study. Final character art, damage effects and fight audio
are still ahead.

## Slip and counter

Start in range. Watch the red lead glove rise. On **SLIP**, push the right stick
up or down to take your head off the line. On **COUNTER NOW**, release the stick
and throw a punch in range. A green flash on the partner's waistband confirms the counter
landed. Gold means an ordinary punch landed. A red flash on your waistband
means the partner caught you.

The partner starts a jab every 2.5 seconds while in range. A miss gives you
0.65 seconds to start a single counter. Stepping away can beat the jab, but you
still need to be close enough to land your reply. Step back in to resume.

The standalone Mac game caps the frame rate at 30 FPS to reduce load during local practice.

Unreal package extensions are assigned to Git LFS. Run `git lfs install` before
adding binary assets.

## Verification

The Intel Mac build and headless Unreal test passed with Unreal Engine 5.5.4
and Xcode 16.4. The test `BoxingDev.Sparring.JabAndCounter` checks movement,
foot planting, rear-foot pivot, six punches to both targets, uppercut button
pairs, one-two contact and counter timing at simulated frame rates of 15, 30,
60 and 120 FPS. The new layout still needs a hands-on DualSense check. The Windows build has
yet to be tested.
