# BOXING DEV

Offline Unreal Engine prototype for a boxing game. The gym and both placeholders
are generated when play starts. The practice partner stays in place.

## Run locally

Use Unreal Engine 5.5 with a compatible full Xcode installation on macOS.
Open BoxingDev.uproject, build the BoxingDevEditor module if prompted, and choose
Play in the editor. The startup level is empty until play starts.

| Action | DualSense | Keyboard |
| --- | --- | --- |
| Step around the ring | Left stick | WASD |
| Lean and return to neutral | Right stick | Arrow keys |
| Jab | Cross | Space |

Start with a jab from the spawn point, then step closer and jab again. A
contact flashes the practice partner's torso. Move toward the corners to check
the ring limits. Release each stick to check for drift. Use a paired physical
DualSense to verify the controller mapping.

Unreal package extensions are assigned to Git LFS. Run `git lfs install` before
adding binary assets.

## Verification

The Intel Mac build and standalone gym startup were verified with Unreal
Engine 5.5.4 and Xcode 16.4. Physical DualSense playtesting is pending.
