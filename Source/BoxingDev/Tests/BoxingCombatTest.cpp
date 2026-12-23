#include "../BoxingGymMode.h"

#if WITH_DEV_AUTOMATION_TESTS
#include "../BoxerRig.h"
#include "Engine/Engine.h"
#include "Engine/World.h"
#include "Misc/AutomationTest.h"
#include "Misc/ScopeExit.h"

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FBoxingCombatTest, "BoxingDev.Combat.RangeAndDefense",
    EAutomationTestFlags::ClientContext | EAutomationTestFlags::ProductFilter)

bool FBoxingCombatTest::RunTest(const FString& Parameters)
{
    using namespace BoxingCombat;
    using P = EBoxingPunch;
    UWorld* World = GEngine->GetCurrentPlayWorld();
    if (!TestNotNull(TEXT("Game world"),World)) return false;

    const FBoxingBuild Build = FBoxingBuild::ForCorner(false);
    for (int32 I=1; I<=6; ++I)
    {
        const FPunchMotion& M = MotionFor(P(I));
        TestTrue(TEXT("Cancel, live and recovery phases ordered"), M.CancelEnd < M.ActiveStart &&
            M.ActiveStart < M.Peak && M.Peak < M.Duration && !M.Active(0,M.CancelEnd) &&
            M.Active(M.ActiveStart,M.Peak) && !M.Active(M.Peak,M.Duration));
        FCondition State;
        FImpact Strike{1.f,500.f,.84f,1.f,1.f,1.f,0.f,false};
        const float Full = State.Impact(M,Build,Strike);
        Strike.Plant = 0.f;
        TestTrue(TEXT("A lifted foot costs power"),State.Impact(M,Build,Strike)<Full);
        Strike.Plant = 1.f;
        Strike.Quality = .2f;
        TestTrue(TEXT("Graze below clean"),State.Impact(M,Build,Strike)<Full);
        Strike.Quality = 1.f;
        State.Spend(2.f);
        TestTrue(TEXT("Exhausted power drops and remains bounded"),State.Stamina==0.f &&
            State.Impact(M,Build,Strike)<Full && Full<=1.f);
        State.Miss(M);
        TestTrue(TEXT("Whiff opens a finite window"),State.Exposed>0.f && State.Balance<1.f);
        for (int32 T=0; T<400; ++T) State.Tick(1.f/60.f,false,false,0,0);
        TestTrue(TEXT("Rest recovers resources"),State.Stamina==1.f && State.Balance==1.f && State.Exposed==0.f);
    }
    auto* Blue = World->SpawnActor<ABoxingFighter>(FVector(0,0,2000),FRotator::ZeroRotator);
    auto* Red = World->SpawnActor<ABoxingFighter>(FVector(100,0,2000),FRotator(0,180,0));
    ON_SCOPE_EXIT { if (Blue) Blue->Destroy(); if (Red) Red->Destroy(); };
    if (!TestNotNull(TEXT("Blue"),Blue) || !TestNotNull(TEXT("Red"),Red)) return false;
    Blue->SetOpponent(Red);
    Blue->bMobilePartner = false;
    for (int32 Rate : {15,30,60,120})
    {
        auto Run = [&](float Seconds, float Slip=0.f)
        {
            const int32 Count = FMath::CeilToInt(Seconds*Rate);
            for (int32 I=0; I<Count; ++I)
                Blue->AdvanceDrill(Seconds/Count,FVector2D::ZeroVector,FVector2D(0,Slip));
        };
        Blue->PartnerTime = -30.f;
        Blue->Condition = Red->Condition = FCondition{};
        Red->SetActorLocation(FVector(116,0,2000));
        Blue->RequestPunch(P::Jab,false);
        Run(.50f);
        TestEqual(TEXT("Inside blue reach registers once"),Red->Condition.Contacts,1);
        Red->SetActorLocation(FVector(118,0,2000));
        Blue->RequestPunch(P::Jab,false);
        Run(.16f);
        TestTrue(TEXT("Outside blue reach misses"),Blue->LastResult==EDrillCue::Missed &&
            Red->Condition.Contacts==1 && Blue->Condition.Exposed>0.f);
        Run(.36f);
        // The red jab has three extra cm. Start its tell explicitly at the same gap.
        Blue->Exchange = ABoxingFighter::EExchange::Jab;
        Blue->PartnerTime = 0.f;
        Run(1.08f);
        TestEqual(TEXT("Red reaches across the same gap just once"),Blue->Condition.Contacts,1);
        Blue->PartnerTime = -30.f;
        Red->SetActorLocation(FVector(100,0,2000));
        Blue->PunchButton(P::Jab,true);
        Run(.025f);
        Blue->SetBlocking(true);
        Blue->PunchButton(P::Jab,false);
        Run(.4f);
        TestTrue(TEXT("Feint rewinds without contact or stuck punch"),Red->Condition.Contacts==1 &&
            !Blue->bFeint && Blue->PunchTime<0 && Blue->HighGuard>.99f);
        Blue->RequestPunch(P::Straight,true);
        Run(.64f);
        TestTrue(TEXT("Held block still permits a body shot"),Red->Condition.Contacts==2 &&
            Red->Condition.Stamina<.99f && Blue->HighGuard>.99f);
        Blue->SetBlocking(false);
        Run(.15f);
        Blue->RequestPunch(P::Jab,false);
        Run(.075f);
        Blue->SetBlocking(true);
        Run(.40f);
        TestTrue(TEXT("Late guard cannot cancel committed jab"),Red->Condition.Contacts==3 && !Blue->bFeint);
        Blue->SetBlocking(false);
        Blue->PartnerTime = 0.f;
        Blue->Exchange = ABoxingFighter::EExchange::Jab;
        Run(.45f);
        Blue->SetBlocking(true);
        Run(.23f);
        TestTrue(TEXT("Timed guard parries once and opens counter"),Blue->LastResult==EDrillCue::Parried &&
            Blue->CounterRemaining>0 && Blue->Condition.Contacts==1 && Blue->Condition.Guard<1.f);
        Run(.45f);
        Blue->Condition.Guard=.20f;
        Blue->PartnerTime=0.f;
        Blue->Exchange=ABoxingFighter::EExchange::Jab;
        Run(.62f);
        TestTrue(TEXT("Weak shell leaks force"),Blue->LastResult==EDrillCue::Partial &&
            Blue->Condition.Balance<1.f && Blue->CounterRemaining==0.f);
        Blue->SetBlocking(false);
        Run(.56f);
        Blue->PartnerTime = -30.f;
        Run(.25f,1.f);
        Run(.12f,-1.f);
        TestTrue(TEXT("Rapid slip reversal ducks"),Blue->UpperBody->GetRelativeLocation().Z<85);
        Run(.65f);
        TestTrue(TEXT("Roll recovers to neutral"),Blue->RollTime==0.f &&
            Blue->UpperBody->GetRelativeLocation().Equals(FVector(0,0,100),.1));
        Blue->RequestPunch(P::RearHook,false);
        Run(.055f);
        Blue->SetBlocking(true);
        Blue->SetBlocking(false);
        Blue->RequestPunch(P::Jab,false);
        Run(.70f);
        TestTrue(TEXT("One queued jab follows a cancelled hook and both hands reset"),
            Red->Condition.Contacts==4 && Blue->LastHit==P::Jab && Blue->PunchTime<0.f &&
            !Blue->bFeint && Blue->Queued==P::None &&
            Blue->LeadGlove->GetRelativeLocation().Equals(GuardPosition,.01) &&
            Blue->RearGlove->GetRelativeLocation().Equals(RearGuard,.01));
        // Repeat the fresh 2-3-6 input cadence at minimum stamina. Require all
        // three distinct impacts and recovery, allowing for slower hand travel.
        Blue->Condition.Stamina = 0.f;
        Blue->RequestPunch(P::Straight,false);
        Run(.26f);
        Blue->RequestPunch(P::LeadHook,true);
        Run(.38f);
        TestTrue(TEXT("Tired hook follows straight"),Blue->CurrentPunch==P::LeadHook &&
            Red->Condition.Contacts>=5);
        Blue->RequestPunch(P::RearUppercut,false);
        TestTrue(TEXT("Tired third command buffered"),Blue->Queued==P::RearUppercut);
        Run(.90f);
        TestTrue(TEXT("Exhausted 2-3-6 finishes exactly once per shot"),Red->Condition.Contacts==7 &&
            Blue->LastHit==P::RearUppercut && !Blue->bLastBody && Blue->PunchTime<0 &&
            Blue->Queued==P::None && Blue->LeadGlove->GetRelativeLocation().Equals(GuardPosition,.01) &&
            Blue->RearGlove->GetRelativeLocation().Equals(RearGuard,.01));
        AddInfo(FString::Printf(TEXT("Combat %d FPS: blue contacts %d, red %d, guard %.2f, balance %.2f"),
            Rate,Red->Condition.Contacts,Blue->Condition.Contacts,Blue->Condition.Guard,Blue->Condition.Balance));
    }
    return true;
}
#endif
