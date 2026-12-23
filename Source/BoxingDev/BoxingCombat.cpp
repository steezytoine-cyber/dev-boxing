#include "BoxingCombat.h"

namespace BoxingCombat
{
const FPunchMotion& MotionFor(EBoxingPunch Punch)
{
    // Guard, apex, time to apex, total time, mobility, first active time,
    // last feint time, relative power, stamina cost and balance cost on a miss.
    static const FPunchMotion Profiles[] = {
        {GuardPosition,{89,0,55},.12f,.34f,.18f,.060f,.055f,.66f,.050f,.075f},
        {RearGuard,    {92,0,55},.18f,.48f,.08f,.085f,.080f,.98f,.092f,.165f},
        {GuardPosition,{81,-4,54},.19f,.46f,.13f,.095f,.090f,.86f,.080f,.140f},
        {RearGuard,    {82,4,54},.22f,.52f,.07f,.110f,.100f,1.0f,.106f,.190f},
        {GuardPosition,{76,-3,55},.20f,.48f,.09f,.105f,.095f,.89f,.088f,.150f},
        {RearGuard,    {77,3,55},.23f,.53f,.06f,.120f,.110f,1.0f,.110f,.200f}
    };
    static_assert(UE_ARRAY_COUNT(Profiles) == int32(EBoxingPunch::RearUppercut));
    return Profiles[FMath::Max(0,int32(Punch)-1)];
}

void FCondition::Spend(float Cost)
{
    Stamina = FMath::Max(0.f, Stamina-Cost);
    Rest = .38f;
}

void FCondition::Tick(float Dt, bool Busy, bool Covering, float Speed, float Lean)
{
    Rest = FMath::Max(0.f,Rest-Dt);
    GuardRest = FMath::Max(0.f,GuardRest-Dt);
    Exposed = FMath::Max(0.f,Exposed-Dt);
    if (!Busy && Rest <= 0.f)
        Stamina = FMath::Min(1.f,Stamina + Dt * (Covering ? .105f : .21f));
    if (!Covering && GuardRest <= 0.f)
        Guard = FMath::Min(1.f,Guard + Dt * .32f);
    const float Stable = 1.f - .23f*FMath::Clamp(Speed/160.f,0.f,1.f) - .20f*Lean;
    Balance = FMath::FInterpConstantTo(Balance,Stable,Dt,Balance > Stable ? 1.8f :
        Exposed > 0.f ? .08f : Busy ? .20f : .63f);
}

void FCondition::Miss(const FPunchMotion& Motion)
{
    Balance = FMath::Max(0.f,Balance-Motion.Stability);
    Exposed = Motion.Duration-Motion.Peak;
}

void FCondition::Receive(float Power, bool Body)
{
    ++Contacts;
    Balance = FMath::Max(0.f,Balance - Power*(Body ? .20f : .26f));
    if (Body) Spend(.17f*Power);
    Exposed = FMath::Max(Exposed,Power*.19f);
}

float FCondition::Impact(const FPunchMotion& Motion, const FBoxingBuild& Build, const FImpact& S) const
{
    const float Mechanics = .52f + .17f*S.Plant + .15f*S.Rotation + .16f*S.Transfer;
    const float Contact = (.28f+.72f*S.Quality) * (.73f+.27f*FMath::Clamp(S.Speed/480.f,0.f,1.f))
        * (1.f-.32f*FMath::Min(1.f,FMath::Abs(S.ReachFraction-.84f)));
    const float Condition = (.60f+.40f*Balance) * (1.f-.34f*Fatigue());
    const float Relative = FMath::Clamp(1.f+S.ClosingSpeed/1200.f,.88f,1.12f);
    return FMath::Clamp(Motion.Power*Build.Strength*Mechanics*Contact*Condition*Relative*
        (S.Counter ? 1.16f : 1.f),0.f,1.f);
}
}
