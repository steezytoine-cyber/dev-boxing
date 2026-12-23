#include "BoxingFootwork.h"

namespace
{
FVector InsideCanvas(FVector Point)
{
    Point.X = FMath::Clamp(Point.X, -284., 284.);
    Point.Y = FMath::Clamp(Point.Y, -284., 284.);
    return Point;
}

double SoleYaw(const FTransform& Root, int32 Side, bool bSouthpaw)
{
    return FRotator::NormalizeAxis(Root.Rotator().Yaw +
        (Side ? 19.5 : -19.5) + (bSouthpaw ? -12.5 : 12.5));
}
}

FVector FBoxingFootwork::TravelVelocity(const FVector& Previous, const FVector& Stick,
                                       const FVector& Facing, float Mobility, float Dt)
{
    const FVector Input = Stick.GetClampedToMaxSize(1.);
    const double Forward = FVector::DotProduct(Facing, Input.GetSafeNormal());
    const double Speed = 128. + FMath::Abs(Forward) * (Forward >= 0 ? 32. : 12.);
    const FVector Desired = Input * Speed * Mobility;
    // A reversal must brake first, even at the same stick magnitude.
    const bool bBrake = FVector::DotProduct(Previous, Desired - Previous) < 0.;
    return Previous + (Desired - Previous).GetClampedToMaxSize((bBrake ? 1800. : 1250.) * Dt);
}

FVector FBoxingFootwork::Anchor(const FTransform& Root, int32 Side, bool bSouthpaw)
{
    const bool bLead = Side == (bSouthpaw ? 1 : 0);
    return InsideCanvas(Root.TransformPosition(FVector(bLead ? 24. : -26., Side ? 16. : -16., 0.)));
}

void FBoxingFootwork::Reset(const FTransform& Root, bool bSouthpaw)
{
    *this = FBoxingFootwork();
    for (int32 I = 0; I < 2; ++I)
    {
        Feet[I] = Anchor(Root, I, bSouthpaw);
        Yaw[I] = SoleYaw(Root, I, bSouthpaw);
    }
}

void FBoxingFootwork::Advance(const FTransform& Root, const FVector& Velocity, bool bSouthpaw,
                              bool bSwitching, float Dt)
{
    const double Speed = Velocity.Size2D();
    const FVector Targets[] = {Anchor(Root,0,bSouthpaw), Anchor(Root,1,bSouthpaw)};
    if (MovingFoot == INDEX_NONE)
    {
        const double Left = FVector::Dist2D(Feet[0], Targets[0]);
        const double Right = FVector::Dist2D(Feet[1], Targets[1]);
        const double Worst = FMath::Max(Left,Right);
        const bool bWalking = Speed > 5.;
        const double TurnL = FMath::Abs(FRotator::NormalizeAxis(SoleYaw(Root,0,bSouthpaw)-Yaw[0]));
        const double TurnR = FMath::Abs(FRotator::NormalizeAxis(SoleYaw(Root,1,bSouthpaw)-Yaw[1]));
        if (Worst < (bWalking ? 1.5 : .5) && FMath::Max(TurnL,TurnR) < 3.) return;

        if (bSwitching && FMath::Min(Left,Right) > 25.)
        {
            MovingFoot = bSouthpaw ? 0 : 1;
        }
        else if (bWalking && Worst < 7.)
        {
            // Step out on the side of travel. Dominant travel axis breaks diagonal ties.
            const FVector Local = Root.InverseTransformVectorNoScale(Velocity);
            MovingFoot = FMath::Abs(Local.Y) >= FMath::Abs(Local.X)
                ? (Local.Y < 0. ? 0 : 1) : ((Local.X > 0.) != bSouthpaw ? 0 : 1);
        }
        else
        {
            MovingFoot = Left + .1*TurnL > Right + .1*TurnR ? 0 : 1;
        }
        LiftOff = Feet[MovingFoot];
        TakeoffYaw = Yaw[MovingFoot];
        Elapsed = 0.f;
        Duration = bSwitching ? .14f : bWalking ?
            FMath::Lerp(.136f,.097f,FMath::SmoothStep(40.f,145.f,float(Speed))) : .104f;
        // A small range correction should skim the canvas, not look like a full step.
        const double Travel = FVector::Dist2D(LiftOff,Targets[MovingFoot]) + Speed * Duration;
        Clearance = FMath::Clamp(float(Travel * .14), .45f, 4.2f);
    }

    const int32 I = MovingFoot;
    Elapsed = FMath::Min(Duration, Elapsed + Dt);
    const float Phase = Elapsed / Duration;
    const float T = FMath::SmoothStep(0.f,1.f,Phase);
    // Retarget while the boot is airborne so a short tap doesn't commit to a full stride.
    // Limit the trailing foot's approach to the planted one in the current stance frame.
    FVector Goal = Targets[I] + Velocity * (Duration - Elapsed + .042f);
    if (!bSwitching && Speed > 5.)
    {
        const FVector& Support = Feet[1-I];
        FVector Span = Root.InverseTransformVectorNoScale(Goal - Support);
        const double Lateral = I ? 1. : -1.;
        const double Forward = I == (bSouthpaw ? 1 : 0) ? 1. : -1.;
        Span.Y = Lateral * FMath::Clamp(Lateral * Span.Y, 18., 52.);
        Span.X = Forward * FMath::Clamp(Forward * Span.X, 30., 70.);
        Goal = Support + Root.TransformVectorNoScale(Span);
    }
    Lift = FMath::Square(4.f * Phase * (1.f - Phase));
    Feet[I] = FMath::Lerp(LiftOff, InsideCanvas(Goal), double(T));
    Feet[I].Z = Root.GetLocation().Z + Lift * Clearance;
    Yaw[I] = FRotator::NormalizeAxis(TakeoffYaw + T *
        FRotator::NormalizeAxis(SoleYaw(Root,I,bSouthpaw) - TakeoffYaw));
    if (Elapsed >= Duration) MovingFoot = INDEX_NONE;
}
