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
| Jab | Cross | Space |

## Slip and counter

Start in range. Watch the red lead glove rise. On **SLIP**, push the right stick
up or down to take your head off the line. On **COUNTER NOW**, release the stick
and tap Cross. A green flash confirms the counter landed. Gold means an ordinary
jab landed. A red flash on your fighter means the partner caught you.

The partner starts a jab every 2.5 seconds while in range. A miss gives you
0.65 seconds to start a single counter. Stepping away can beat the jab, but you
still need to be close enough to land your reply. Step back in to resume.

The standalone Mac game caps the frame rate at 30 FPS to reduce load during local practice.

Unreal package extensions are assigned to Git LFS. Run `git lfs install` before
adding binary assets.

## Verification

The Intel Mac build and headless Unreal test passed with Unreal Engine 5.5.4
and Xcode 16.4. The test `BoxingDev.Sparring.JabAndCounter` checks timing and
contact at simulated frame rates of 15, 30, 60 and 120 FPS. Visual feedback
and physical DualSense timing still need a hands-on check for this drill.
