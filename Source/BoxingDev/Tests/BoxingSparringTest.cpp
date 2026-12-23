#include "../BoxingGymMode.h"

#if WITH_DEV_AUTOMATION_TESTS
#include "../BoxerRig.h"
#include "Components/ModelComponent.h"
#include "ProceduralMeshComponent.h"
#include "Engine/Engine.h"
#include "Engine/Level.h"
#include "Engine/World.h"
#include "GameFramework/PlayerController.h"
#include "GameFramework/InputSettings.h"
#include "EnhancedInputComponent.h"
#include "EnhancedPlayerInput.h"
#include "InputMappingContext.h"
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
    if (World->GetMapName().EndsWith(TEXT("Entry")))
    {
        for (const UModelComponent* Brush : World->PersistentLevel->ModelComponents)
        {
            TestTrue(TEXT("Startup brush leaves the ring clear"),
                !Brush || (!Brush->IsVisible() && !Brush->IsCollisionEnabled()));
        }
    }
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
    CheckBinding(TEXT("Block"), EKeys::Gamepad_RightTrigger);
    CheckBinding(TEXT("Block"), EKeys::F);
    CheckBinding(TEXT("PartnerFootwork"), EKeys::Gamepad_DPad_Up);
    CheckBinding(TEXT("PartnerFootwork"), EKeys::P);
    CheckBinding(TEXT("SwitchStance"), EKeys::Gamepad_DPad_Down);
    CheckBinding(TEXT("Jab"), EKeys::Gamepad_FaceButton_Left);
    CheckBinding(TEXT("RearStraight"), EKeys::Gamepad_FaceButton_Top);
    CheckBinding(TEXT("LeadHook"), EKeys::Gamepad_FaceButton_Bottom);
    CheckBinding(TEXT("RearHook"), EKeys::Gamepad_FaceButton_Right);
    CheckBinding(TEXT("BodyShot"), EKeys::Gamepad_LeftShoulder);

    auto* Enhanced = Cast<UEnhancedPlayerInput>(Controller->PlayerInput);
    auto* Bindings = Player->FindComponentByClass<UEnhancedInputComponent>();
    if (!TestNotNull(TEXT("Enhanced player input"), Enhanced) ||
        !TestNotNull(TEXT("Enhanced fighter bindings"), Bindings) ||
        !TestNotNull(TEXT("Fight mapping context"), Player->FightControls.Get())) return false;
    const TArray<UInputComponent*> Stack{Bindings};
    auto Press = [&](FKey Key, bool bDown)
    {
        Controller->InputKey(FInputKeyParams(Key, bDown ? IE_Pressed : IE_Released, bDown ? 1. : 0., true));
        Controller->PlayerInput->ProcessInputStack(Stack, 1.f/60.f, false);
    };
    Press(EKeys::Gamepad_LeftShoulder, true);
    Press(EKeys::Gamepad_RightTrigger, true);
    TestTrue(TEXT("L1 and R2 route to low guard"), Player->bBlocking && Player->bBodyHeld);
    Press(EKeys::Gamepad_RightTrigger, false);
    Press(EKeys::Gamepad_LeftShoulder, false);
    TestTrue(TEXT("Both modifiers release"), !Player->bBlocking && !Player->bBodyHeld);
    Press(EKeys::Gamepad_FaceButton_Left, true);
    TestTrue(TEXT("Square routes to the jab"), Player->Pending == EPunch::Jab);
    Press(EKeys::Gamepad_FaceButton_Bottom, true);
    TestTrue(TEXT("Square and Cross route to lead uppercut"), Player->CurrentPunch == EPunch::LeadUppercut);
    Press(EKeys::Gamepad_FaceButton_Left, false);
    Press(EKeys::Gamepad_FaceButton_Bottom, false);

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
        TestTrue(TEXT("Partner starts mobile"), Boxer->IsPartnerMoving());
        Boxer->TogglePartnerFootwork(); // Isolate the existing fixed-distance cases.
        TestFalse(TEXT("Stationary drill remains available"), Boxer->IsPartnerMoving());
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
            const auto& Bones = Fighter->Rig->Bones;
            TestEqual(TEXT("All physical bones present"), Bones.Reference.GetRawBoneNum(), int32(FBoxerSkeleton::Count));
            for (int32 Bone = 1; Bone < Bones.Reference.GetRawBoneNum(); ++Bone)
            {
                const int32 Parent = Bones.Reference.GetParentIndex(Bone);
                TestTrue(TEXT("Local bone pose follows parent"), Parent >= 0 && Parent < Bone &&
                    (Bones.Local[Bone] * Bones.Pose[Parent]).Equals(Bones.Pose[Bone], .001));
            }
            TestEqual(TEXT("All body segments present"), Fighter->Rig->Parts.Num(), 12);
            for (const auto& Part : Fighter->Rig->Parts)
            {
                TestTrue(TEXT("Rig has registered geometry and a material"),
                    Part->IsRegistered() && Part->GetNumSections() > 0 &&
                    !Part->GetProcMeshSection(0)->ProcIndexBuffer.IsEmpty() && Part->GetMaterial(0));
            }
        }

        // Both shoulders now share indexed geometry with the chest and neck.
        auto CheckSeams = [this](const UBoxerRig* Rig)
        {
            const auto* Skin = Rig->Parts[1]->GetProcMeshSection(0);
            if (!TestNotNull(TEXT("Continuous upper body"), Skin)) return;
            const auto& Vertices = Skin->ProcVertexBuffer;
            TestTrue(TEXT("Anatomical model loaded"), Vertices.Num() > 6000);
            bool bValid = true;
            for (int32 I = 0; I < Skin->ProcIndexBuffer.Num(); I += 3)
            {
                for (int32 J = 0; J < 3; ++J)
                {
                    const FVector& A = Vertices[Skin->ProcIndexBuffer[I+J]].Position;
                    const FVector& B = Vertices[Skin->ProcIndexBuffer[I+(J+1)%3]].Position;
                    bValid &= !A.ContainsNaN() && FVector::DistSquared(A,B) < 25.*25.;
                }
            }
            TestTrue(TEXT("Skin remains finite without detached triangles"), bValid);
        };
        CheckSeams(Boxer->Rig);
        CheckSeams(Partner->Rig);
        const FVector InitialRear = Boxer->RearGlove->GetRelativeLocation();
        const FVector InitialLead = Boxer->LeadGlove->GetRelativeLocation();
        const FVector RestHead = Partner->Head->GetRelativeLocation();
        TestTrue(TEXT("Corners have distinct training profiles"), Partner->Rig->bRedCorner && !Boxer->Rig->bRedCorner);
        Partner->ShowContact(FLinearColor::White, EPunch::Straight, false, false, .1f);
        TestTrue(TEXT("Contact starts without snapping the head"), Partner->Head->GetRelativeLocation().Equals(RestHead));
        Advance(.078f, Neutral);
        const double Graze = FVector::Distance(RestHead, Partner->Head->GetRelativeLocation());
        Advance(.24f, Neutral);
        Partner->ShowContact(FLinearColor::White, EPunch::Straight, false, false, 1.f);
        Advance(.078f, Neutral);
        TestTrue(TEXT("Clean contact moves the head farther than a graze"),
            Graze > 0 && FVector::Distance(RestHead, Partner->Head->GetRelativeLocation()) > Graze * 1.75);
        Advance(.24f, Neutral);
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
            const float Sample = Expected == EPunch::Jab ? .16f : .26f;
            Advance(Sample, Neutral);
            Boxer->PunchButton(First, false);
            TestTrue(Case + TEXT(" scored with the intended hand and target"),
                Boxer->bPunchConnected && Boxer->LastHit == Expected && Boxer->bLastBody == bBody &&
                Partner->bBodyImpact == bBody && Boxer->GetContactLabel().Contains(bBody ? TEXT("BODY") : TEXT("HEAD")));
            const double Height = Boxer->ActiveGlove()->GetComponentLocation().Z - Boxer->GetActorLocation().Z;
            TestTrue(Case + TEXT(" glove height"), bBody ? Height < 135 : Height > 135);
            const int32 Fist = IsRearPunch(Expected) != Boxer->Rig->IsSouthpaw() ?
                FBoxerSkeleton::GloveR : FBoxerSkeleton::GloveL;
            TestTrue(Case + TEXT(" physical glove tracks contact target"),
                Boxer->Rig->GetComponentTransform().TransformPosition(Boxer->Rig->Bones.Pose[Fist].GetLocation())
                    .Equals(Boxer->ActiveGlove()->GetComponentLocation(), .01));
            CheckSeams(Boxer->Rig);
            const FVector Recoil = Partner->Head->GetRelativeLocation() - RestHead;
            const bool bRight = IsRearPunch(Expected) != Boxer->Rig->IsSouthpaw();
            if (bBody)
            {
                TestTrue(Case + TEXT(" folds the torso"), Recoil.X > 0 && Recoil.Z < -1);
            }
            else if (IsHookPunch(Expected))
            {
                TestTrue(Case + TEXT(" turns away from the correct glove"), bRight ? Recoil.Y > 1 : Recoil.Y < -1);
            }
            else if (IsUppercutPunch(Expected))
            {
                TestTrue(Case + TEXT(" raises the chin"), Recoil.Z > 1 && Recoil.X < 0);
            }
            else
            {
                TestTrue(Case + TEXT(" recoils down the line"), Recoil.X < -1);
            }
            Advance(.64f - Sample, Neutral);
            TestTrue(Case + TEXT(" settles without drift"), Partner->Head->GetRelativeLocation().Equals(RestHead, .01));
            TestTrue(Case + TEXT(" returned to guard without extra punch"),
                Boxer->PunchTime < 0.f && Boxer->Queued == EPunch::None && Boxer->Pending == EPunch::None &&
                Boxer->LeadGlove->GetRelativeLocation().Equals(Boxer->Rig->InStance(InitialLead), .01) &&
                Boxer->RearGlove->GetRelativeLocation().Equals(Boxer->Rig->InStance(InitialRear), .01));
        };
        const FVector LeftBoot = Boxer->Rig->Gait.Feet[0];
        const FVector RightBoot = Boxer->Rig->Gait.Feet[1];
        for (bool bSouthpaw : {false, true})
        {
            if (bSouthpaw)
            {
                Boxer->SwitchStance();
                Advance(.08f, Neutral);
                TestTrue(TEXT("Switch steps back with the old lead and keeps the other boot down"),
                    Boxer->Rig->Gait.Feet[0].Z > LeftBoot.Z && Boxer->Rig->Gait.Feet[1].Equals(RightBoot, .01));
                Advance(.32f, Neutral);
                TestTrue(TEXT("Southpaw sets the right hand and foot forward"),
                    Boxer->GetStanceLabel() == TEXT("SOUTHPAW") &&
                    Boxer->Rig->Gait.Feet[1].X > Boxer->Rig->Gait.Feet[0].X &&
                    Boxer->LeadGlove->GetRelativeLocation().Y > 0);
            }
            for (bool bBody : {false, true})
            {
                for (EPunch Key : {EPunch::Jab, EPunch::Straight, EPunch::LeadHook, EPunch::RearHook})
                {
                    Throw(Key, EPunch::None, Key, bBody);
                }
                Throw(EPunch::Jab, EPunch::LeadHook, EPunch::LeadUppercut, bBody);
                Throw(EPunch::LeadHook, EPunch::Jab, EPunch::LeadUppercut, bBody);
                Throw(EPunch::Straight, EPunch::RearHook, EPunch::RearUppercut, bBody);
                Throw(EPunch::RearHook, EPunch::Straight, EPunch::RearUppercut, bBody);
            }

            const TCHAR* Hand = bSouthpaw ? TEXT("LEFT") : TEXT("RIGHT");
            TestTrue(TEXT("Rear uppercut names the physical hand"), Boxer->GetContactLabel().Contains(Hand));

            // Measure fresh timing independently of the preceding 16-shot matrix.
            // RangeAndDefense covers the same rhythm with depleted stamina.
            Boxer->Condition = BoxingCombat::FCondition{};
            // 2-3-6 at mixed heights. Each new shoulder starts before the other
            // glove has come home, without dropping the queued target or hand.
            Boxer->RequestPunch(EPunch::Straight, false);
            Advance(.26f, Neutral);
            Boxer->RequestPunch(EPunch::LeadHook, true);
            Advance(.14f, Neutral);
            TestTrue(TEXT("Rear glove is returning as the hook starts"),
                Boxer->CurrentPunch == EPunch::LeadHook && Boxer->TurnCarry > 0.f &&
                Boxer->RearGlove->GetRelativeLocation().X > InitialRear.X);
            Advance(.24f, Neutral);
            TestTrue(TEXT("Hook connects downstairs"),
                Boxer->bPunchConnected && Boxer->LastHit == EPunch::LeadHook && Boxer->bLastBody);
            Boxer->RequestPunch(EPunch::RearUppercut, false);
            Advance(.35f, Neutral);
            TestTrue(TEXT("Rear uppercut follows upstairs"),
                Boxer->bPunchConnected && Boxer->LastHit == EPunch::RearUppercut && !Boxer->bLastBody);
            Advance(.45f, Neutral);
            TestTrue(TEXT("Chain resolves into the correct guard"),
                Boxer->PunchTime < 0.f && Boxer->Queued == EPunch::None &&
                Boxer->LeadGlove->GetRelativeLocation().Equals(Boxer->Rig->InStance(InitialLead), .01) &&
                Boxer->RearGlove->GetRelativeLocation().Equals(Boxer->Rig->InStance(InitialRear), .01));
        }
        Boxer->SwitchStance();
        Advance(.40f, Neutral);
        TestTrue(TEXT("Orthodox stance recovers both original foot plants"),
            Boxer->Rig->Gait.Feet[0].Equals(LeftBoot, .01) && Boxer->Rig->Gait.Feet[1].Equals(RightBoot, .01));

        Boxer->Condition = BoxingCombat::FCondition{};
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
        // Record movement between rendered samples, including the handoff between punches.
        Boxer->LastResult = EDrillCue::None;
        Boxer->PunchButton(EPunch::Jab, true);
        float JabContact = -1.f;
        float StraightContact = -1.f;
        float Overlap = 0.f;
        double PeakTravel = 0.;
        const float Dt = 1.f / Rate;
        for (int32 Frame = 0; Frame < Rate; ++Frame)
        {
            if (Frame == FMath::RoundToInt(Rate * .1f))
            {
                Boxer->PunchButton(EPunch::Jab, false);
                Boxer->PunchButton(EPunch::Straight, true);
                Boxer->PunchButton(EPunch::Straight, false);
            }
            const FVector Lead = Boxer->LeadGlove->GetComponentLocation();
            const FVector RearHand = Boxer->RearGlove->GetComponentLocation();
            Boxer->AdvanceDrill(Dt, FVector2D::ZeroVector, FVector2D::ZeroVector);
            PeakTravel = FMath::Max3(PeakTravel,
                FVector::Distance(Lead, Boxer->LeadGlove->GetComponentLocation()),
                FVector::Distance(RearHand, Boxer->RearGlove->GetComponentLocation()));
            if (Boxer->CurrentPunch == EPunch::Straight && Boxer->PunchTime >= 0.f &&
                Boxer->LeadGlove->GetRelativeLocation().X > InitialLead.X)
            {
                Overlap += Dt;
            }
            if (Boxer->bPunchConnected && Boxer->CurrentPunch == EPunch::Jab && JabContact < 0)
            {
                JabContact = (Frame + 1) * Dt;
            }
            if (Boxer->LastResult == EDrillCue::OneTwo && JabContact > 0 && StraightContact < 0)
            {
                StraightContact = (Frame + 1) * Dt;
            }
        }
        AddInfo(FString::Printf(TEXT("Motion %d FPS: jab %.0f ms, straight %.0f ms, overlap %.0f ms, peak %.1f cm/frame"),
            Rate, JabContact * 1000, StraightContact * 1000, Overlap * 1000, PeakTravel));
        TestTrue(TEXT("Both punches land in order"), JabContact > 0 && JabContact < .21f &&
            StraightContact > JabContact + .10f && StraightContact < .52f);
        TestTrue(TEXT("No single-frame teleport"), PeakTravel < 1050. * Dt);
        if (Rate >= 30)
        {
            TestTrue(TEXT("Straight starts before the jab has fully returned"), Overlap > 0);
        }
        Boxer->PartnerTime = -1.5f;

        const auto* RearBoot = Boxer->Rig->Parts.FindByPredicate([Boxer](const auto& Part)
        {
            return Part->GetComponentLocation().Equals(Boxer->Rig->Gait.Feet[1], .01);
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
        TestTrue(TEXT("Lead glove protects the cheek"), Boxer->LeadGlove->GetRelativeLocation().Z > InitialLead.Z);
        Boxer->RequestPunch(EPunch::Jab, false);
        Advance(.18f, Neutral);
        TestTrue(TEXT("Straight recovery prevents an immediate jab"),
            Boxer->CurrentPunch == EPunch::Straight && Boxer->PunchTime > .3f);
        Advance(.15f, Neutral);
        TestTrue(TEXT("Hands and rear foot recover"), Boxer->PunchTime < 0.f &&
            Boxer->LeadGlove->GetRelativeLocation().Equals(InitialLead, .01) &&
            Boxer->RearGlove->GetRelativeLocation().Equals(InitialRear, .01) &&
            (*RearBoot)->GetComponentTransform().Equals(Rest, .01));

        Boxer->RequestPunch(EPunch::Jab, false);
        Advance(.06f, Neutral);
        Boxer->RequestPunch(EPunch::Straight, false);
        Boxer->RequestPunch(EPunch::Straight, false);
        Advance(.11f, Neutral);
        TestTrue(TEXT("Jab reaches first"), Boxer->GetDrillCue() == EDrillCue::Landed &&
            Boxer->RearGlove->GetRelativeLocation().Z > InitialRear.Z &&
            Boxer->RearGlove->GetRelativeLocation().X < InitialRear.X);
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

        using EExchange = ABoxingFighter::EExchange;
        TestTrue(TEXT("Second exchange is a one-two"), Boxer->Exchange == EExchange::OneTwo);
        Boxer->SetBlocking(true);
        Advance(1.7f, Neutral);
        TestTrue(TEXT("High cover rises before the one-two"), Boxer->HighGuard > .99f &&
            Boxer->LeadGlove->GetRelativeLocation().Z > 50 && Boxer->GetDrillCue() == EDrillCue::OneTwoIncoming);
        Advance(.39f, Neutral);
        TestTrue(TEXT("First glove caught on guard"), Boxer->LastResult == EDrillCue::BlockedHigh &&
            Boxer->ContactTime == 0.f && Boxer->CounterRemaining == 0.f && Boxer->GuardKick > 0);
        Advance(.28f, Neutral);
        TestTrue(TEXT("Second glove caught without damage"), Boxer->bSecondShot &&
            Boxer->LastResult == EDrillCue::BlockedHigh && Boxer->GuardKick > 0 && Boxer->ContactTime == 0.f);
        Advance(1.8f, Neutral);
        TestTrue(TEXT("Third exchange telegraphs a body straight"), Boxer->GetDrillCue() == EDrillCue::BodyIncoming);
        Boxer->SetBodyHeld(true);
        Advance(.39f, Neutral);
        TestTrue(TEXT("Low guard stops the body straight"), Boxer->LastResult == EDrillCue::BlockedLow &&
            Boxer->LowGuard > .99f && Boxer->ContactTime == 0.f);
        Advance(.52f, Neutral);
        TestTrue(TEXT("Drill loops back to jab"), Boxer->Exchange == EExchange::Jab);
        Advance(2.f, Neutral);
        TestTrue(TEXT("Low guard leaves head open"), Boxer->GetDrillCue() == EDrillCue::TookJab);
        Boxer->SetBodyHeld(false);
        Advance(.6f, Neutral);
        TestTrue(TEXT("Changing levels restores high guard"), Boxer->HighGuard > .99f && Boxer->LowGuard == 0);
        Boxer->Exchange = EExchange::Body;
        Boxer->PartnerTime = 0.f;
        Advance(.70f, Neutral);
        TestTrue(TEXT("High guard leaves body open"), Boxer->LastResult == EDrillCue::TookBody && Boxer->bBodyImpact);
        Advance(.50f, Neutral);
        Boxer->RequestPunch(EPunch::Jab, false);
        Advance(.14f, Neutral);
        TestTrue(TEXT("Punching opens guard and reaches target"), Boxer->HighGuard == 0.f && Boxer->bPunchConnected);
        Advance(.38f, Neutral);
        TestTrue(TEXT("Guard resumes after punch"), Boxer->HighGuard > .99f);
        Boxer->SetBlocking(false);
        Advance(.16f, Neutral);
        TestTrue(TEXT("Trigger release restores hands"), Boxer->HighGuard == 0.f &&
            Boxer->LeadGlove->GetRelativeLocation().Equals(InitialLead, .01));
        Boxer->PartnerTime = 0.f;
        Boxer->Exchange = EExchange::OneTwo;
        Advance(.69f, FVector2D(0, 1));
        TestTrue(TEXT("Slip first jab without opening counter early"), !Boxer->bPartnerConnected && Boxer->CounterRemaining == 0);
        Advance(.30f, FVector2D(0, 1));
        TestTrue(TEXT("Slip both opens counter"), Boxer->GetDrillCue() == EDrillCue::CounterNow);
        Advance(.75f, Neutral);
        // Isolate the legacy single-jab timing cases from the rotating drill.
        Boxer->Exchange = EExchange::Jab;
        Boxer->PartnerTime = -1.4f;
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

        Boxer->Exchange = EExchange::Jab;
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

        Boxer->Exchange = EExchange::Jab;
        Advance(1.25f, Neutral);
        Advance(0.4f, Neutral, FVector2D(-1, 0));
        TestTrue(TEXT("Step back avoids the committed jab"), Boxer->GetDrillCue() == EDrillCue::CounterNow);
        Boxer->RequestPunch(EPunch::Jab, false);
        Advance(0.15f, Neutral);
        TestTrue(TEXT("Counter still requires reach"), Boxer->GetDrillCue() == EDrillCue::Missed);
        TestTrue(TEXT("Miss leaves partner in guard"), Partner->ContactTime == 0.f &&
            Partner->Head->GetRelativeLocation().Equals(RestHead, .01));
        Advance(.22f, Neutral);
        Boxer->RequestPunch(EPunch::Straight, false);
        Advance(.2f, Neutral);
        TestTrue(TEXT("A long straight can still fall short"),
            !Boxer->bPunchConnected && Boxer->GetDrillCue() == EDrillCue::Missed);
        Advance(2.58f, Neutral);
        TestTrue(TEXT("Partner waits when out of range"), Boxer->GetDrillCue() == EDrillCue::StepCloser);
        Boxer->Exchange = EExchange::Jab;
        Advance(0.4f, Neutral, FVector2D(1, 0));
        Advance(1.7f, Neutral);
        TestTrue(TEXT("Stepping in restarts the drill"), Boxer->GetDrillCue() == EDrillCue::Slip);
        Boxer->RequestPunch(EPunch::Jab, false);
        Advance(0.15f, Neutral);
        TestTrue(TEXT("Early jab earns no counter"), Boxer->bPunchConnected && !Boxer->bCounterAttempt);

        Advance(.5f, Neutral);
        const FVector2D SideStep(0, 1);
        const FVector Origin = Boxer->GetActorLocation();
        const FVector Rear = Boxer->Rig->Gait.Feet[1];
        auto RearToe = [&]()
        {
            const FVector Local = Boxer->Rig->Bones.Pose[FBoxerSkeleton::BallR].GetLocation();
            return Boxer->Rig->GetComponentTransform().TransformPosition(Local);
        };
        const FVector PlantedToe = RearToe();
        Advance(.03f, Neutral, SideStep);
        TestTrue(TEXT("Weight builds before full step speed"),
            Boxer->FootVelocity.Size2D() > 0 && Boxer->FootVelocity.Size2D() < 90);
        Advance(.07f, Neutral, SideStep);
        const double FreeTravel = FVector::Dist2D(Origin, Boxer->GetActorLocation());
        TestTrue(TEXT("Support boot stays planted during the first step"),
            Rear.Equals(Boxer->Rig->Gait.Feet[1], .01) && Boxer->Rig->Gait.Feet[0].Z > Rear.Z);
        TestTrue(TEXT("Support toe stays fixed as torso tracks opponent"), RearToe().Equals(PlantedToe,.05));
        Advance(.55f, Neutral);
        TestTrue(TEXT("Both boots settle after release"), Boxer->FootVelocity.IsNearlyZero() &&
            Boxer->Rig->Gait.MovingFoot == INDEX_NONE &&
            Boxer->Rig->Gait.Feet[0].Equals(Boxer->Rig->StancePoint(0), .51) &&
            Boxer->Rig->Gait.Feet[1].Equals(Boxer->Rig->StancePoint(1), .51));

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

        // Start a fresh range drill so none of the earlier cue timing is reused.
        auto* Blue = World->SpawnActor<ABoxingFighter>(FVector(-105,0,3000), FRotator::ZeroRotator);
        auto* Red = World->SpawnActor<ABoxingFighter>(FVector(105,0,3000), FRotator(0,180,0));
        ON_SCOPE_EXIT
        {
            if (Blue) Blue->Destroy();
            if (Red) Red->Destroy();
        };
        if (!Blue || !Red)
        {
            AddError(TEXT("Could not spawn mobile drill"));
            return false;
        }
        Blue->SetOpponent(Red);
        auto Run = [&](float Seconds, FVector2D Lean = FVector2D::ZeroVector)
        {
            const int32 Frames = FMath::CeilToInt(Seconds * Rate);
            for (int32 I = 0; I < Frames; ++I)
            {
                Blue->AdvanceDrill(Seconds / Frames, Neutral, Lean);
            }
        };
        const FVector StartBoot = Red->Rig->Gait.Feet[1];
        Run(.12f);
        TestTrue(TEXT("Partner takes a planted step toward range"),
            Red->GetActorLocation().X < 105 && Red->Rig->Gait.Feet[1].Equals(StartBoot,.1));
        Run(1.55f);
        TestTrue(TEXT("Partner closes distance then circles"),
            Blue->GetDistanceTo(Red) < 110 && FMath::Abs(Red->GetActorLocation().Y) > 8);
        const FVector Fixed = Red->GetActorLocation();
        Blue->TogglePartnerFootwork();
        Run(.24f);
        TestTrue(TEXT("Fixed mode stops movement without teleporting"), Fixed.Equals(Red->GetActorLocation(),.01));
        Blue->TogglePartnerFootwork();
        Blue->PartnerTime = -.28f;
        Run(.36f);
        const FVector Committed = Red->GetActorLocation();
        Run(.68f, FVector2D(0,1));
        TestTrue(TEXT("Partner plants through jab"), Committed.Equals(Red->GetActorLocation(), .01));
        TestTrue(TEXT("Slipping moving partner opens counter"), Blue->CounterRemaining > 0);
        Run(.38f);
        TestTrue(TEXT("Partner stays in reach during counter"), Committed.Equals(Red->GetActorLocation(), .01));
        const double Before = Blue->GetDistanceTo(Red);
        Run(.43f);
        TestTrue(TEXT("Partner takes a back step on reset"), Blue->GetDistanceTo(Red) > Before + 5);
        Blue->SetActorLocation(FVector(164,256,3000));
        Red->SetActorLocation(FVector(264,256,3000));
        Blue->PartnerTime = -1.5f;
        Run(.45f);
        TestTrue(TEXT("Partner circles away from the ropes"),
            Red->GetActorLocation().Y < 250 && Red->GetActorLocation().X <= 264 &&
            Blue->GetDistanceTo(Red) >= 75.99f);
    }
    return true;
}
#endif
