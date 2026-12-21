#include "../BoxingGymMode.h"

#if WITH_DEV_AUTOMATION_TESTS
#include "../BoxerRig.h"
#include "ProceduralMeshComponent.h"
#include "Engine/Engine.h"
#include "Engine/World.h"
#include "GameFramework/PlayerController.h"
#include "Misc/AutomationTest.h"
#include "Misc/ScopeExit.h"

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FBoxingSparringTest, "BoxingDev.Sparring.JabAndCounter",
    EAutomationTestFlags::ClientContext | EAutomationTestFlags::ProductFilter)

bool FBoxingSparringTest::RunTest(const FString& Parameters)
{
    UWorld* World = GEngine->GetCurrentPlayWorld();
    if (!TestNotNull(TEXT("Game world"), World))
    {
        return false;
    }
    APlayerController* Controller = World->GetFirstPlayerController();
    if (!TestNotNull(TEXT("Player controller"), Controller))
    {
        return false;
    }
    const auto* Player = Cast<ABoxingFighter>(Controller->GetPawn());
    if (!TestNotNull(TEXT("Possessed fighter"), Player) ||
        !TestNotNull(TEXT("Practice partner"), Player->Opponent.Get()))
    {
        return false;
    }
    TestNotNull(TEXT("Drill feedback is installed"), Cast<ABoxingDrillHUD>(Controller->GetHUD()));
#if PLATFORM_MAC
    TestTrue(TEXT("Standalone Mac gym respects the frame budget"),
             GEngine->GetMaxFPS() > 0.f && GEngine->GetMaxFPS() <= 30.f);
#endif

    // Exercise the actual pawn transforms and contact sweeps without moving the live pair.
    for (int32 Rate : {15, 30, 60, 120})
    {
        AddInfo(FString::Printf(TEXT("Exercising sparring at %d FPS"), Rate));
        auto* Boxer = World->SpawnActor<ABoxingFighter>(FVector(-50, 0, 2000), FRotator::ZeroRotator);
        auto* Partner = World->SpawnActor<ABoxingFighter>(FVector(50, 0, 2000), FRotator(0, 180, 0));
        ON_SCOPE_EXIT
        {
            if (Boxer)
            {
                Boxer->Destroy();
            }
            if (Partner)
            {
                Partner->Destroy();
            }
        };
        if (!TestNotNull(TEXT("Test boxer"), Boxer) || !TestNotNull(TEXT("Test partner"), Partner))
        {
            return false;
        }
        Boxer->SetOpponent(Partner);
        const FVector2D Neutral = FVector2D::ZeroVector;
        auto Advance = [Boxer, Rate](float Seconds, FVector2D Lean, FVector2D Step = FVector2D::ZeroVector)
        {
            const int32 Frames = FMath::CeilToInt(Seconds * Rate);
            for (int32 Frame = 0; Frame < Frames; ++Frame)
            {
                Boxer->AdvanceDrill(Seconds / Frames, Step, Lean);
            }
        };

        for (auto* Fighter : {Boxer, Partner})
        {
            TestEqual(TEXT("All body segments present"), Fighter->Rig->Parts.Num(), 16);
            for (const auto& Part : Fighter->Rig->Parts)
            {
                TestTrue(TEXT("Rig has registered geometry and a material"),
                    Part->IsRegistered() && Part->GetNumSections() > 0 &&
                    !Part->GetProcMeshSection(0)->ProcIndexBuffer.IsEmpty() && Part->GetMaterial(0));
            }
        }

        Advance(1.8f, Neutral);
        TestTrue(TEXT("Partner signals a single jab"), Boxer->GetDrillCue() == EDrillCue::Slip);
        Advance(0.4f, Neutral);
        TestTrue(TEXT("Standing still takes the jab"), Boxer->GetDrillCue() == EDrillCue::TookJab);
        TestTrue(TEXT("Hit closes the counter window"), Boxer->CounterRemaining == 0.f);
        Advance(0.4f, Neutral);
        TestTrue(TEXT("Hand returns to guard"), Partner->LeadGlove->GetRelativeLocation().Equals(FVector(31, -14, 38)));

        Advance(1.7f, Neutral);
        Advance(0.4f, FVector2D(0, 1));
        TestTrue(TEXT("Slip opens a counter"), Boxer->GetDrillCue() == EDrillCue::CounterNow);
        Boxer->StartJab();
        Advance(0.15f, Neutral);
        TestTrue(TEXT("Return to center and counter"), Boxer->GetDrillCue() == EDrillCue::CounterLanded);
        Advance(0.21f, Neutral);
        Boxer->StartJab();
        Advance(0.15f, Neutral);
        TestTrue(TEXT("Only one counter per miss"), Boxer->GetDrillCue() == EDrillCue::Landed);

        Advance(1.59f, Neutral);
        Advance(0.4f, FVector2D(0, -1));
        TestTrue(TEXT("Opposite slip works"), Boxer->GetDrillCue() == EDrillCue::CounterNow);
        Advance(0.7f, Neutral);
        Boxer->StartJab();
        Advance(0.15f, Neutral);
        TestTrue(TEXT("Late jab is ordinary contact"), Boxer->GetDrillCue() == EDrillCue::Landed);

        Advance(1.25f, Neutral);
        Advance(0.4f, Neutral, FVector2D(-1, 0));
        TestTrue(TEXT("Step back avoids the committed jab"), Boxer->GetDrillCue() == EDrillCue::CounterNow);
        Boxer->StartJab();
        Advance(0.15f, Neutral);
        TestTrue(TEXT("Counter still requires reach"), Boxer->GetDrillCue() == EDrillCue::Missed);
        Advance(3.f, Neutral);
        TestTrue(TEXT("Partner waits when out of range"), Boxer->GetDrillCue() == EDrillCue::StepCloser);
        Advance(0.4f, Neutral, FVector2D(1, 0));
        Advance(1.7f, Neutral);
        TestTrue(TEXT("Stepping in restarts the drill"), Boxer->GetDrillCue() == EDrillCue::Slip);
        Boxer->StartJab();
        Advance(0.15f, Neutral);
        TestTrue(TEXT("Early jab earns no counter"), Boxer->bJabConnected && !Boxer->bCounterAttempt);

        Advance(.5f, Neutral);
        const FVector2D SideStep(0, 1);
        const FVector Origin = Boxer->GetActorLocation();
        const FVector Rear = Boxer->Rig->Feet[1];
        Advance(.03f, Neutral, SideStep);
        TestTrue(TEXT("Weight builds before full step speed"),
            Boxer->FootVelocity.Size2D() > 0 && Boxer->FootVelocity.Size2D() < 90);
        Advance(.07f, Neutral, SideStep);
        const double FreeTravel = FVector::Dist2D(Origin, Boxer->GetActorLocation());
        TestTrue(TEXT("Support boot stays planted during the first step"),
            Rear.Equals(Boxer->Rig->Feet[1], .01) && Boxer->Rig->Feet[0].Z > Rear.Z);
        Advance(.55f, Neutral);
        TestTrue(TEXT("Both boots settle after release"), Boxer->FootVelocity.IsNearlyZero() &&
            Boxer->Rig->MovingFoot == INDEX_NONE &&
            Boxer->Rig->Feet[0].Equals(Boxer->Rig->StancePoint(0), .51) &&
            Boxer->Rig->Feet[1].Equals(Boxer->Rig->StancePoint(1), .51));

        const FVector Planted = Boxer->GetActorLocation();
        const FRotator Aim = Boxer->GetActorRotation();
        Boxer->StartJab();
        Advance(.1f, Neutral, SideStep);
        TestTrue(TEXT("Jab commits to its line and limits lateral travel"),
            Aim.Equals(Boxer->GetActorRotation(), .01) &&
            FVector::Dist2D(Planted, Boxer->GetActorLocation()) < FreeTravel * .5);
        TestTrue(TEXT("Moving jab connected"), Boxer->bJabConnected);
        TestEqual(TEXT("Glove stops at surface of head"),
            FVector::Distance(Boxer->LeadGlove->GetComponentLocation(),
                Partner->Head->GetComponentLocation()), 19., .15);
        Advance(.4f, Neutral, SideStep);
        TestTrue(TEXT("Steering and guard recover"), Boxer->JabTime < 0.f &&
            Boxer->FootVelocity.Size2D() > 120 && !Aim.Equals(Boxer->GetActorRotation(), 1.) &&
            Boxer->LeadGlove->GetRelativeLocation().Equals(FVector(31, -14, 38)));
    }
    return true;
}
#endif
