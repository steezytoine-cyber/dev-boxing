#pragma once
#include "BoxingPunch.h"

// Distances in cm, clocks in seconds, resources normalized to [0,1].
struct FBoxingBuild
{
    float UpperArm, ForearmToGlove, Shoulder, Strength;
    float ReachDelta() const { return UpperArm + ForearmToGlove - 67.f; }
    static FBoxingBuild ForCorner(bool Red)
    {
        return Red ? FBoxingBuild{32.5f,37.5f,17.f,1.04f} : FBoxingBuild{31,36,14,1};
    }
};

struct FPunchMotion
{
    FVector Guard, Target;
    float Peak, Duration, Mobility;
    float ActiveStart, CancelEnd, Power, Cost, Stability;
    bool Active(float Before, float Now) const { return Before < Peak && Now >= ActiveStart; }
    FVector Endpoint(bool Body, const FBoxingBuild& Build) const
    {
        return FVector(Target.X + Build.ReachDelta(), Target.Y, Body ? 27. : Target.Z);
    }
};

namespace BoxingCombat
{
    inline const FVector GuardPosition(31,-14,38);
    inline const FVector RearGuard(23,14,41);
    const FPunchMotion& MotionFor(EBoxingPunch Punch);

    struct FImpact
    {
        float Quality, Speed, ReachFraction, Plant, Rotation, Transfer, ClosingSpeed;
        bool Counter;
    };

    struct FCondition
    {
        float Stamina = 1, Balance = 1, Guard = 1;
        float Rest = 0, Exposed = 0, GuardRest = 0;
        int32 Contacts = 0;
        float Fatigue() const { return 1.f - FMath::SmoothStep(0.f,.38f,Stamina); }
        void Tick(float Dt, bool Busy, bool Covering, float Speed, float Lean);
        void Spend(float Cost);
        void Miss(const FPunchMotion& Motion);
        void Receive(float Power, bool Body);
        float Impact(const FPunchMotion& Motion, const FBoxingBuild& Build, const FImpact& Sample) const;
    };
}
