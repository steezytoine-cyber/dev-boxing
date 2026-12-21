#pragma once

#include "CoreMinimal.h"

// Orthodox punching tree. Odd numbers use the lead hand.
enum class EBoxingPunch : uint8
{
    None, Jab, Straight, LeftHook, RightHook, LeftUppercut, RightUppercut
};

inline bool IsRearPunch(EBoxingPunch Punch)
{
    return Punch == EBoxingPunch::Straight || Punch == EBoxingPunch::RightHook ||
           Punch == EBoxingPunch::RightUppercut;
}

inline bool IsHookPunch(EBoxingPunch Punch)
{
    return Punch == EBoxingPunch::LeftHook || Punch == EBoxingPunch::RightHook;
}

inline bool IsUppercutPunch(EBoxingPunch Punch)
{
    return Punch == EBoxingPunch::LeftUppercut || Punch == EBoxingPunch::RightUppercut;
}
