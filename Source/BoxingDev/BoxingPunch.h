#pragma once

#include "CoreMinimal.h"

// Stance-relative punching tree. Odd numbers use the lead hand.
enum class EBoxingPunch : uint8
{
    None, Jab, Straight, LeadHook, RearHook, LeadUppercut, RearUppercut
};

inline bool IsRearPunch(EBoxingPunch Punch)
{
    return Punch == EBoxingPunch::Straight || Punch == EBoxingPunch::RearHook ||
           Punch == EBoxingPunch::RearUppercut;
}

inline bool IsHookPunch(EBoxingPunch Punch)
{
    return Punch == EBoxingPunch::LeadHook || Punch == EBoxingPunch::RearHook;
}

inline bool IsUppercutPunch(EBoxingPunch Punch)
{
    return Punch == EBoxingPunch::LeadUppercut || Punch == EBoxingPunch::RearUppercut;
}
