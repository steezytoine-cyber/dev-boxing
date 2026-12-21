#include "../BoxingGymMode.h"

#if WITH_DEV_AUTOMATION_TESTS
#include "../BoxerRig.h"
#include "ProceduralMeshComponent.h"
#include "Engine/Engine.h"
#include "Engine/World.h"
#include "GameFramework/PlayerController.h"
#include "GameFramework/InputSettings.h"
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

    using EPunch = EBoxingPunch;
    auto CheckBinding = [this](FName Action, const FKey& Key)
    {
        TArray<FInputActionKeyMapping> Mappings;
        UInputSettings::GetInputSettings()->GetActionMappingByName(Action, Mappings);
        TestTrue(FString::Printf(TEXT("%s uses %s"), *Action.ToString(), *Key.ToString()),
            Mappings.ContainsByPredicate([&Key](const FInputActionKeyMapping& Map) { return Map.Key == Key; }));
    };
    CheckBinding(TEXT("Jab"), EKeys::Gamepad_FaceButton_Left);
    CheckBinding(TEXT("RearStraight"), EKeys::Gamepad_FaceButton_Top);
    CheckBinding(TEXT("LeftHook"), EKeys::Gamepad_FaceButton_Bottom);
    CheckBinding(TEXT("RightHook"), EKeys::Gamepad_FaceButton_Right);
    CheckBinding(TEXT("BodyShot"), EKeys::Gamepad_LeftShoulder);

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

        const FVector RearGuard = Boxer->RearGlove->GetRelativeLocation();
        const FVector LeadGuard = Boxer->LeadGlove->GetRelativeLocation();
        // Hold the partner in guard while checking chord order, height and recovery.
        Boxer->PartnerTime = -45.f;
        auto Throw = [&](EPunch First, EPunch Second, EPunch Expected, bool bBody)
        {
            const FString Case = FString::Printf(TEXT("Punch %d %s"), static_cast<int32>(Expected),
                bBody ? TEXT("body") : TEXT("head"));
            Boxer->SetBodyHeld(bBody);
            Boxer->PunchButton(First, true);
            Advance(.03f, Neutral);
            if (Second != EPunch::None)
            {
                Boxer->PunchButton(Second, true);
                Boxer->PunchButton(Second, false);
            }
            Boxer->SetBodyHeld(false);
            Advance(.26f, Neutral);
            Boxer->PunchButton(First, false);
            TestTrue(Case + TEXT(" scored with the intended hand and target"),
                Boxer->bPunchConnected && Boxer->LastHit == Expected && Boxer->bLastBody == bBody &&
                Partner->bBodyImpact == bBody && Boxer->GetContactLabel().Contains(bBody ? TEXT("BODY") : TEXT("HEAD")));
            const double Height = Boxer->ActiveGlove()->GetComponentLocation().Z - Boxer->GetActorLocation().Z;
            TestTrue(Case + TEXT(" glove height"), bBody ? Height < 135 : Height > 135);
            Advance(.38f, Neutral);
            TestTrue(Case + TEXT(" returned to guard without extra punch"),
                Boxer->PunchTime < 0.f && Boxer->Queued == EPunch::None && Boxer->Pending == EPunch::None &&
                Boxer->LeadGlove->GetRelativeLocation().Equals(LeadGuard, .01) &&
                Boxer->RearGlove->GetRelativeLocation().Equals(RearGuard, .01));
        };
        for (bool bBody : {false, true})
        {
            for (EPunch Key : {EPunch::Jab, EPunch::Straight, EPunch::LeftHook, EPunch::RightHook})
            {
                Throw(Key, EPunch::None, Key, bBody);
            }
            Throw(EPunch::Jab, EPunch::LeftHook, EPunch::LeftUppercut, bBody);
            Throw(EPunch::LeftHook, EPunch::Jab, EPunch::LeftUppercut, bBody);
            Throw(EPunch::Straight, EPunch::RightHook, EPunch::RightUppercut, bBody);
            Throw(EPunch::RightHook, EPunch::Straight, EPunch::RightUppercut, bBody);
        }

        // Opposite hands can be pressed within the chord window to queue a mixed-height one-two.
        Boxer->PunchButton(EPunch::Jab, true);
        Advance(.02f, Neutral);
        Boxer->SetBodyHeld(true);
        Boxer->PunchButton(EPunch::Straight, true);
        Boxer->PunchButton(EPunch::Jab, false);
        Boxer->PunchButton(EPunch::Straight, false);
        Boxer->SetBodyHeld(false);
        Advance(.15f, Neutral);
        TestTrue(TEXT("Square still jabs to head"), Boxer->LastHit == EPunch::Jab && !Boxer->bLastBody);
        Advance(.32f, Neutral);
        TestTrue(TEXT("Triangle finishes the one-two downstairs"),
            Boxer->GetDrillCue() == EDrillCue::OneTwo && Boxer->bLastBody);
        Advance(.4f, Neutral);
        Boxer->PartnerTime = -1.5f;

        const auto* RearBoot = Boxer->Rig->Parts.FindByPredicate([Boxer](const auto& Part)
        {
            return Part->GetComponentLocation().Equals(Boxer->Rig->Feet[1], .01);
        });
        if (!TestNotNull(TEXT("Rear boot is at the planted foot"), RearBoot))
        {
            return false;
        }
        const FVector Toe(18, 0, 0);
        const FTransform Rest = (*RearBoot)->GetComponentTransform();
        Boxer->RequestPunch(EPunch::Straight, false);
        Advance(.18f, Neutral);
        TestTrue(TEXT("Rear straight connects"), Boxer->GetDrillCue() == EDrillCue::StraightLanded);
        TestEqual(TEXT("Rear glove stops at the head"),
            FVector::Distance(Boxer->RearGlove->GetComponentLocation(), Partner->Head->GetComponentLocation()),
            19., .15);
        const FTransform Pivot = (*RearBoot)->GetComponentTransform();
        TestTrue(TEXT("Rear heel rises around a planted toe"),
            Pivot.TransformPosition(Toe).Equals(Rest.TransformPosition(Toe), .01) &&
            Pivot.GetLocation().Z > Rest.GetLocation().Z + 3.);
        TestTrue(TEXT("Lead glove protects the cheek"), Boxer->LeadGlove->GetRelativeLocation().Z > LeadGuard.Z);
        Boxer->RequestPunch(EPunch::Jab, false);
        Advance(.18f, Neutral);
        TestTrue(TEXT("Straight recovery prevents an immediate jab"),
            Boxer->CurrentPunch == EPunch::Straight && Boxer->PunchTime > .3f);
        Advance(.15f, Neutral);
        TestTrue(TEXT("Hands and rear foot recover"), Boxer->PunchTime < 0.f &&
            Boxer->LeadGlove->GetRelativeLocation().Equals(LeadGuard, .01) &&
            Boxer->RearGlove->GetRelativeLocation().Equals(RearGuard, .01) &&
            (*RearBoot)->GetComponentTransform().Equals(Rest, .01));

        Boxer->RequestPunch(EPunch::Jab, false);
        Advance(.06f, Neutral);
        Boxer->RequestPunch(EPunch::Straight, false);
        Boxer->RequestPunch(EPunch::Straight, false);
        Advance(.11f, Neutral);
        TestTrue(TEXT("Jab reaches first"), Boxer->GetDrillCue() == EDrillCue::Landed &&
            Boxer->RearGlove->GetRelativeLocation().Equals(RearGuard, .01));
        Advance(.29f, Neutral);
        TestTrue(TEXT("Two clean contacts score a one-two"), Boxer->GetDrillCue() == EDrillCue::OneTwo);
        Advance(.34f, Neutral);
        TestTrue(TEXT("One follow-up per jab"), Boxer->PunchTime < 0.f && Boxer->Queued == EPunch::None);

        // The opening exchange above uses 1.31 seconds of the original drill clock.
        Advance(.49f, Neutral);
        TestTrue(TEXT("Partner signals a single jab"), Boxer->GetDrillCue() == EDrillCue::Slip);
        Advance(0.4f, Neutral);
        TestTrue(TEXT("Standing still takes the jab"), Boxer->GetDrillCue() == EDrillCue::TookJab);
        TestTrue(TEXT("Hit closes the counter window"), Boxer->CounterRemaining == 0.f);
        Advance(0.4f, Neutral);
        TestTrue(TEXT("Hand returns to guard"), Partner->LeadGlove->GetRelativeLocation().Equals(FVector(31, -14, 38)));

        Advance(1.7f, Neutral);
        Advance(0.4f, FVector2D(0, 1));
        TestTrue(TEXT("Slip opens a counter"), Boxer->GetDrillCue() == EDrillCue::CounterNow);
        Boxer->RequestPunch(EPunch::Jab, false);
        Advance(0.15f, Neutral);
        TestTrue(TEXT("Return to center and counter"), Boxer->GetDrillCue() == EDrillCue::CounterLanded);
        Advance(0.21f, Neutral);
        Boxer->RequestPunch(EPunch::Jab, false);
        Advance(0.15f, Neutral);
        TestTrue(TEXT("Only one counter per miss"), Boxer->GetDrillCue() == EDrillCue::Landed);

        Advance(1.59f, Neutral);
        Advance(0.4f, FVector2D(0, -1));
        TestTrue(TEXT("Opposite slip works"), Boxer->GetDrillCue() == EDrillCue::CounterNow);
        Boxer->RequestPunch(EPunch::Straight, false);
        Advance(.2f, Neutral);
        TestTrue(TEXT("Rear straight can counter a slip"), Boxer->GetDrillCue() == EDrillCue::CounterLanded);
        Advance(.5f, Neutral);
        Boxer->RequestPunch(EPunch::Jab, false);
        Advance(0.15f, Neutral);
        TestTrue(TEXT("Late jab is ordinary contact"), Boxer->GetDrillCue() == EDrillCue::Landed);

        Advance(1.25f, Neutral);
        Advance(0.4f, Neutral, FVector2D(-1, 0));
        TestTrue(TEXT("Step back avoids the committed jab"), Boxer->GetDrillCue() == EDrillCue::CounterNow);
        Boxer->RequestPunch(EPunch::Jab, false);
        Advance(0.15f, Neutral);
        TestTrue(TEXT("Counter still requires reach"), Boxer->GetDrillCue() == EDrillCue::Missed);
        Advance(.22f, Neutral);
        Boxer->RequestPunch(EPunch::Straight, false);
        Advance(.2f, Neutral);
        TestTrue(TEXT("A long straight can still fall short"),
            !Boxer->bPunchConnected && Boxer->GetDrillCue() == EDrillCue::Missed);
        Advance(2.58f, Neutral);
        TestTrue(TEXT("Partner waits when out of range"), Boxer->GetDrillCue() == EDrillCue::StepCloser);
        Advance(0.4f, Neutral, FVector2D(1, 0));
        Advance(1.7f, Neutral);
        TestTrue(TEXT("Stepping in restarts the drill"), Boxer->GetDrillCue() == EDrillCue::Slip);
        Boxer->RequestPunch(EPunch::Jab, false);
        Advance(0.15f, Neutral);
        TestTrue(TEXT("Early jab earns no counter"), Boxer->bPunchConnected && !Boxer->bCounterAttempt);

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
        Boxer->RequestPunch(EPunch::Jab, false);
        Advance(.1f, Neutral, SideStep);
        TestTrue(TEXT("Jab commits to its line and limits lateral travel"),
            Aim.Equals(Boxer->GetActorRotation(), .01) &&
            FVector::Dist2D(Planted, Boxer->GetActorLocation()) < FreeTravel * .5);
        TestTrue(TEXT("Moving jab connected"), Boxer->bPunchConnected);
        TestEqual(TEXT("Glove stops at surface of head"),
            FVector::Distance(Boxer->LeadGlove->GetComponentLocation(),
                Partner->Head->GetComponentLocation()), 19., .15);
        Advance(.4f, Neutral, SideStep);
        TestTrue(TEXT("Steering and guard recover"), Boxer->PunchTime < 0.f &&
            Boxer->FootVelocity.Size2D() > 120 && !Aim.Equals(Boxer->GetActorRotation(), 1.) &&
            Boxer->LeadGlove->GetRelativeLocation().Equals(FVector(31, -14, 38)));
    }
    return true;
}
#endif
