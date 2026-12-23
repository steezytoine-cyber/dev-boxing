#pragma once

#include "CoreMinimal.h"

// Centimeters, seconds, degrees. Movement and posed feet share this clock.
// Physical left/right indices never change when the lead hand changes.
struct FBoxingFootwork
{
    FVector Feet[2] = {};
    double Yaw[2] = {};
    int32 MovingFoot = INDEX_NONE;
    float Lift = 0.f;

    static FVector TravelVelocity(const FVector& Previous, const FVector& Stick,
        const FVector& Facing, float Mobility, float Dt);
    static FVector Anchor(const FTransform& Root, int32 Side, bool bSouthpaw);
    void Reset(const FTransform& Root, bool bSouthpaw);
    void Advance(const FTransform& Root, const FVector& Velocity, bool bSouthpaw,
                 bool bSwitching, float Dt);

private:
    FVector LiftOff = FVector::ZeroVector;
    double TakeoffYaw = 0.;
    float Duration = 0.f;
    float Elapsed = 0.f;
    float Clearance = 0.f;
};
