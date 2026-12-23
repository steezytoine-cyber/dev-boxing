#include "BoxingGymMode.h"
#include "BoxerRig.h"
#include "HAL/PlatformApplicationMisc.h"
#include "RenderTimer.h"
#include "RHI.h"
#include "EnhancedInputComponent.h"
#include "EnhancedInputSubsystems.h"
#include "InputMappingContext.h"
#include "InputAction.h"
#include "InputModifiers.h"
#include "GameFramework/InputSettings.h"
#include "Engine/LocalPlayer.h"

#if WITH_EDITOR
#include "AssetCompilingManager.h"
#endif
#include "Camera/CameraComponent.h"
#include "Components/InputComponent.h"
#include "Engine/Canvas.h"
#include "Engine/Engine.h"
#include "Engine/World.h"
#include "Modules/ModuleManager.h"

IMPLEMENT_PRIMARY_GAME_MODULE(FDefaultGameModuleImpl, BoxingDev, "BoxingDev");

namespace
{
constexpr float FighterLimit = 264.f;
constexpr float FighterSpacing = 76.f;
// Stationary origins at a centered jab. The actual sweep still decides contact.
float PartnerRange(const UBoxerRig& Partner)
{
    return BoxingCombat::MotionFor(EBoxingPunch::Jab).Endpoint(false,Partner.Dimensions()).X + 9.f + 19.f;
}
constexpr float Windup = 0.48f;
constexpr float FullReach = Windup + 0.16f;
constexpr float CrossStart = FullReach + .12f;
constexpr float CrossDuration = .19f;
constexpr float Recovery = .32f;
constexpr float PartnerPeriod = 2.5f;
constexpr float CounterWindow = 0.65f;
constexpr float ReactionDuration = .285f;
constexpr float FlashDuration = .18f;
const FVector RestHead(9, 0, 55);
const FVector LoadedGlove(23, -14, 47);
using EPunch = EBoxingPunch;
using BoxingCombat::MotionFor;
using BoxingCombat::GuardPosition;
using BoxingCombat::RearGuard;
constexpr float HandOverlap = .085f;
constexpr float ChordWindow = .045f;

FVector PunchPath(EPunch Punch, bool bBody, float Alpha, const FBoxingBuild& Build)
{
    const FPunchMotion& Motion = MotionFor(Punch);
    const FVector Target = Motion.Endpoint(bBody,Build);
    const double Side = IsRearPunch(Punch) ? 1. : -1.;
    const double Height = Target.Z;
    FVector First, Second;
    if (IsHookPunch(Punch))
    {
        // Lift the elbow before turning the glove across the side of the target.
        First = FVector(28, Side * 44, Height - 5);
        Second = FVector(Target.X + 4, Side * 36, Height + 3);
    }
    else if (IsUppercutPunch(Punch))
    {
        // Keep the fist close on the dip and accelerate upward under the chin.
        First = FVector(29, Side * 19, bBody ? 2 : 8);
        Second = FVector(Target.X - 3, Side * 10, Height - 36);
    }
    else
    {
        First = Motion.Guard + FVector(12, 0, bBody ? -6 : 7);
        Second = Target + FVector(-16, Side * 4, 1);
    }
    const double T = Alpha;
    const double U = 1. - T;
    return Motion.Guard * (U*U*U) + First * (3*U*U*T) + Second * (3*U*T*T) + Target * (T*T*T);
}

const FLinearColor Red(0.74f, 0.07f, 0.045f);
const FLinearColor Gold(1.f, 0.63f, 0.1f);
const FLinearColor Mint(0.1f, 1.f, 0.64f);

// Sweep the glove to first contact, then recover from there even at close range.
bool ExtendToTarget(USceneComponent* Glove, const FVector& Destination, const FVector& Center, double Radius, float& Quality)
{
    const FTransform& Parent = Glove->GetAttachParent()->GetComponentTransform();
    const FVector Start = Glove->GetRelativeLocation();
    const FVector Target = Parent.InverseTransformPosition(Center);
    const FVector Line = (Destination - Start).GetSafeNormal();
    const FVector Closest = FMath::ClosestPointOnSegment(Target, Start, Destination);
    if (FVector::DistSquared(Target, Closest) > Radius * Radius)
    {
        Glove->SetRelativeLocation(Destination);
        return false;
    }
    const FVector Offset = Target - Start;
    const double Projection = FVector::DotProduct(Offset, Line);
    const double HalfChord = FMath::Sqrt(FMath::Max(0., Radius * Radius - Offset.SizeSquared()
        + Projection * Projection));
    // A sweep grazing the edge transfers less momentum than a central hit.
    Quality = FMath::Clamp(float(HalfChord / Radius), 0.f, 1.f);
    Glove->SetRelativeLocation(Start + Line * FMath::Max(0., Projection - HalfChord));
    return true;
}

FVector2D Stick(float X, float Y, float DeadZone)
{
    const FVector2D Raw(X, Y);
    const float Magnitude = Raw.Size();
    if (Magnitude <= DeadZone)
    {
        return FVector2D::ZeroVector;
    }
    return Raw / Magnitude * ((FMath::Min(Magnitude, 1.f) - DeadZone) / (1.f - DeadZone));
}

}

ABoxingFighter::ABoxingFighter()
{
    PrimaryActorTick.bCanEverTick = true;
    SetRootComponent(CreateDefaultSubobject<USceneComponent>(TEXT("Feet")));
    UpperBody = CreateDefaultSubobject<USceneComponent>(TEXT("UpperBody"));
    UpperBody->SetupAttachment(RootComponent);
    UpperBody->SetRelativeLocation(FVector(0, 0, 100));

    Head = CreateDefaultSubobject<USceneComponent>(TEXT("Head"));
    Head->SetupAttachment(UpperBody);
    Head->SetRelativeLocation(RestHead);
    LeadGlove = CreateDefaultSubobject<USceneComponent>(TEXT("LeadGlove"));
    LeadGlove->SetupAttachment(UpperBody);
    LeadGlove->SetRelativeLocation(GuardPosition);
    RearGlove = CreateDefaultSubobject<USceneComponent>(TEXT("RearGlove"));
    RearGlove->SetupAttachment(UpperBody);
    RearGlove->SetRelativeLocation(RearGuard);
    Rig = CreateDefaultSubobject<UBoxerRig>(TEXT("BoxerRig"));
    Rig->SetupAttachment(RootComponent);

    RingsideCamera = CreateDefaultSubobject<UCameraComponent>(TEXT("RingsideCamera"));
    RingsideCamera->SetupAttachment(RootComponent);
    RingsideCamera->SetFieldOfView(53.f);
}

void ABoxingFighter::PostInitializeComponents()
{
    Super::PostInitializeComponents();
    if (!GetWorld()->IsGameWorld())
    {
        return;
    }
    if (FParse::Param(FCommandLine::Get(), TEXT("BoxingPortrait"))) PortraitFrame = 0;
    bMeasureFrames = FParse::Param(FCommandLine::Get(), TEXT("BoxingPerf"));
    bMovementDrill = FParse::Param(FCommandLine::Get(), TEXT("BoxingMovement"));
    if (bMovementDrill) bMobilePartner = false;
    Rig->Build();
    UpdatePose();
}

void ABoxingFighter::UpdatePose()
{
    const FTransform& Body = UpperBody->GetRelativeTransform();
    const float Progress = PunchTime / MotionFor(CurrentPunch).Peak;
    float Load = Progress > 0.f && Progress < .55f && CurrentPunch != EPunch::Jab
        ? FMath::Square(FMath::Sin(PI * Progress / .55f)) : 0.f;
    if (TurnCarry > 0.f && PunchTime < HandOverlap)
    {
        Load = FMath::Lerp(TurnCarry, Load, FMath::SmoothStep(0.f, HandOverlap, PunchTime));
    }
    Rig->Pose(Body, Body.TransformPosition(Head->GetRelativeLocation()),
        Body.TransformPosition(LeadGlove->GetRelativeLocation()),
        Body.TransformPosition(RearGlove->GetRelativeLocation()),
        CurrentPunch, Extension, 100.f - Body.GetLocation().Z, Load,
        Head->GetRelativeLocation() - RestHead, bBodyImpact);
}

void ABoxingFighter::SetOpponent(ABoxingFighter* Other)
{
    Opponent = Other;
    Other->SetActorTickEnabled(false);
    Other->LeadGlove->SetRelativeLocation(GuardPosition);
    Other->Rig->SetRedCorner();
    Other->UpdatePose();
}

void ABoxingFighter::ShowContact(FLinearColor Color, EPunch Punch, bool bBody, bool bSouthpaw, float Quality)
{
    // Offsets are in the receiving boxer's space. A left hook carries their
    // head to their left, regardless of which stance delivered it.
    const float Side = IsRearPunch(Punch) != bSouthpaw ? 1.f : -1.f;
    const bool bHook = IsHookPunch(Punch);
    const bool bUpper = IsUppercutPunch(Punch);
    const float Strength = (.40f + .60f * Quality) * (Punch == EPunch::Jab ? .60f : 1.f);
    ReactionStart = Head->GetRelativeLocation() - RestHead;
    if (bBody)
    {
        ReactionPeak = FVector(5, Side * (bHook ? 4 : 1), -9);
    }
    else if (bHook)
    {
        ReactionPeak = FVector(-3, Side * 10, 1);
    }
    else if (bUpper)
    {
        ReactionPeak = FVector(-5, Side * 1.5f, 7);
    }
    else
    {
        ReactionPeak = FVector(-9, Side * 1.2f, 2);
    }
    ReactionPeak *= Strength;
    bBodyImpact = bBody;
    ContactTime = ReactionDuration;
    Rig->SetImpactColor(Color);
}

void ABoxingFighter::FadeContact(float DeltaSeconds)
{
    if (ContactTime <= 0.f)
    {
        return;
    }
    const float Hold = FMath::Min(ImpactHold,DeltaSeconds);
    ImpactHold -= Hold;
    DeltaSeconds -= Hold;
    const float Before = ReactionDuration - ContactTime;
    ContactTime = FMath::Max(0.f, ContactTime - DeltaSeconds);
    const float Age = ReactionDuration - ContactTime;
    const float Peak = bBodyImpact ? .105f : .078f;
    // Load over multiple frames, then settle more slowly back into the
    // current lean. The rendered head and contact target move together.
    const FVector Offset = Age < Peak
        ? FMath::Lerp(ReactionStart, ReactionPeak, FMath::SmoothStep(0.f, Peak, Age))
        : ReactionPeak * (1.f - FMath::SmoothStep(Peak, ReactionDuration, Age));
    Head->SetRelativeLocation(RestHead + Offset);
    if (Before < FlashDuration && Age >= FlashDuration)
    {
        Rig->SetImpactColor(FLinearColor(.93f, .84f, .64f));
    }
}

void ABoxingFighter::CalcCamera(float DeltaSeconds, FMinimalViewInfo& OutResult)
{
    RingsideCamera->GetCameraView(DeltaSeconds, OutResult);
    const FVector Separation = IsValid(Opponent) ? Opponent->GetActorLocation() - GetActorLocation()
                                                : FVector::ZeroVector;
    const FVector Center = GetActorLocation() + Separation * 0.5;
    auto PortraitFocus = [&OutResult](const FVector& Target, float Aperture)
    {
        OutResult.PostProcessBlendWeight = 1.f;
        auto& Settings = OutResult.PostProcessSettings;
        // Keep the same light meter reading for portrait and full-body comparisons.
        Settings.bOverride_AutoExposureMethod = true;
        Settings.AutoExposureMethod = AEM_Manual;
        Settings.bOverride_AutoExposureApplyPhysicalCameraExposure = true;
        Settings.AutoExposureApplyPhysicalCameraExposure = false;
        Settings.bOverride_AutoExposureBias = true;
        Settings.AutoExposureBias = 1.26f;
        Settings.bOverride_DepthOfFieldFocalDistance = true;
        Settings.DepthOfFieldFocalDistance = FVector::Distance(OutResult.Location, Target);
        Settings.bOverride_DepthOfFieldFstop = true;
        Settings.DepthOfFieldFstop = Aperture;
        Settings.bOverride_DepthOfFieldSensorWidth = true;
        Settings.DepthOfFieldSensorWidth = 36.f;
    };
    // Optional static art review. No changes to the playable camera or drill.
    if (PortraitFrame >= 100)
    {
        OutResult.Location = Center + FVector(10,246,62);
        OutResult.Rotation = (Center + FVector(0,0,46) - OutResult.Location).Rotation();
        OutResult.FOV = 42;
        return;
    }
    if (PortraitFrame >= 20)
    {
        const bool bRed = PortraitFrame >= 60;
        const FVector Boxer = bRed && Opponent ? Opponent->GetActorLocation() : GetActorLocation();
        const FVector Focus = Boxer + FVector(bRed ? -8 : 8, 0, 143);
        const bool bClose = PortraitFrame >= 80 || (PortraitFrame >= 40 && PortraitFrame < 60);
        const FVector Sight = Focus + FVector(0, 0, bClose ? 10 : -14);
        OutResult.Location = Focus + (bClose ? FVector(bRed ? -91 : 91, 63, 9) : FVector(bRed ? -123 : 123, 161, -4));
        OutResult.Rotation = (Sight - OutResult.Location).Rotation();
        OutResult.FOV = bClose ? 34 : 41;
        PortraitFocus(Sight, bClose ? 4.f : 2.8f);
        return;
    }
    if (PortraitFrame >= 0)
    {
        const FVector Sight = Center + FVector(0, 0, 83);
        OutResult.Location = Center + FVector(-52, 445, 136);
        OutResult.Rotation = (Sight - OutResult.Location).Rotation();
        OutResult.FOV = 44.f;
        OutResult.PerspectiveNearClipPlane = 177.f;
        PortraitFocus(Sight, 2.4f);
        return;
    }
    const double Pullback = FMath::Max(0., Separation.Size2D() - 120.);
    // Rise for depth so a boxer circling the partner stays in frame.
    const double Depth = FMath::Abs(Separation.Y);
    const double Rise = Depth * FMath::Min(1., Depth / 120.);
    OutResult.Location = Center + FVector(0, 427 + Pullback * .86 + Depth * .3, 229 + Pullback * .46 + Rise);
    OutResult.Rotation = (Center + FVector(0, 0, 85) - OutResult.Location).Rotation();
    // Keep the camera-side ropes out of the sightline when the action moves toward them.
    const FVector View = OutResult.Rotation.Vector();
    const double RopeDepth = FVector::DotProduct(View, FVector(0, 302, 40) - OutResult.Location);
    const double NearBoxer = FVector::DotProduct(View, Center - OutResult.Location)
        - Depth * .5 - 90 * FMath::Abs(View.Z) - 54;
    OutResult.PerspectiveNearClipPlane = FMath::Max(5., FMath::Min(RopeDepth + 4, NearBoxer));
}

void ABoxingFighter::SetupPlayerInputComponent(UInputComponent* Input)
{
    Super::SetupPlayerInputComponent(Input);
    auto* Enhanced = CastChecked<UEnhancedInputComponent>(Input);
    auto* Local = CastChecked<APlayerController>(Controller)->GetLocalPlayer();
    auto* Subsystem = ULocalPlayer::GetSubsystem<UEnhancedInputLocalPlayerSubsystem>(Local);
    if (!Subsystem) return;
    if (FightControls) Subsystem->RemoveMappingContext(FightControls);
    FightControls = NewObject<UInputMappingContext>(this);
    StickActions.Reset();
    const UInputSettings* Settings = UInputSettings::GetInputSettings();
    for (FName Name : {FName("StepHorizontal"), FName("StepVertical"), FName("LeanHorizontal"), FName("LeanVertical")})
    {
        auto* Axis = NewObject<UInputAction>(FightControls);
        Axis->ValueType = EInputActionValueType::Axis1D;
        Axis->AccumulationBehavior = EInputActionAccumulationBehavior::Cumulative;
        TArray<FInputAxisKeyMapping> Keys;
        Settings->GetAxisMappingByName(Name, Keys);
        for (const auto& Key : Keys)
        {
            auto& Mapping = FightControls->MapKey(Axis, Key.Key);
            if (Key.Scale < 0) Mapping.Modifiers.Add(NewObject<UInputModifierNegate>(FightControls));
        }
        StickActions.Add(Axis);
        Enhanced->BindActionValue(Axis);
    }
    auto Button = [&](FName Name)
    {
        auto* Action = NewObject<UInputAction>(FightControls);
        TArray<FInputActionKeyMapping> Keys;
        Settings->GetActionMappingByName(Name, Keys);
        for (const auto& Key : Keys) FightControls->MapKey(Action, Key.Key);
        return Action;
    };
    auto BindHeld = [&](FName Name, void (ABoxingFighter::*Callback)(bool))
    {
        auto* Action = Button(Name);
        Enhanced->BindAction(Action, ETriggerEvent::Started, this, Callback, true);
        Enhanced->BindAction(Action, ETriggerEvent::Completed, this, Callback, false);
    };
    BindHeld(TEXT("BodyShot"), &ABoxingFighter::SetBodyHeld);
    BindHeld(TEXT("Block"), &ABoxingFighter::SetBlocking);
    Enhanced->BindAction(Button(TEXT("PartnerFootwork")), ETriggerEvent::Started, this, &ABoxingFighter::TogglePartnerFootwork);
    Enhanced->BindAction(Button(TEXT("SwitchStance")), ETriggerEvent::Started, this, &ABoxingFighter::SwitchStance);
    auto BindPunch = [&](FName Name, EPunch Punch)
    {
        auto* Action = Button(Name);
        Enhanced->BindAction(Action, ETriggerEvent::Started, this, &ABoxingFighter::PunchButton, Punch, true);
        Enhanced->BindAction(Action, ETriggerEvent::Completed, this, &ABoxingFighter::PunchButton, Punch, false);
    };
    BindPunch(TEXT("Jab"), EPunch::Jab);
    BindPunch(TEXT("RearStraight"), EPunch::Straight);
    BindPunch(TEXT("LeadHook"), EPunch::LeadHook);
    BindPunch(TEXT("RearHook"), EPunch::RearHook);
    BindPunch(TEXT("LeadUppercut"), EPunch::LeadUppercut);
    BindPunch(TEXT("RearUppercut"), EPunch::RearUppercut);
    Subsystem->AddMappingContext(FightControls, 0);
    UE_LOG(LogTemp, Display, TEXT("Boxing Enhanced Input ready: %d mappings"), FightControls->GetMappings().Num());
}

void ABoxingFighter::EndPlay(const EEndPlayReason::Type Reason)
{
    if (auto* PC = Cast<APlayerController>(Controller))
    {
        if (auto* Subsystem = ULocalPlayer::GetSubsystem<UEnhancedInputLocalPlayerSubsystem>(PC->GetLocalPlayer()))
        {
            if (FightControls) Subsystem->RemoveMappingContext(FightControls);
        }
    }
    Super::EndPlay(Reason);
}

void ABoxingFighter::SetBlocking(bool bHeld)
{
    if (bHeld && !bBlocking)
    {
        GuardAge = 0.f;
        // An already held guard never cancels a shot. Preserve a queued combination.
        if (!bMovementDrill && Pending != EPunch::None && PunchTime < 0.f) FlushPending();
        if (!bMovementDrill && PunchTime >= 0.f && !bPunchConnected && !bFeint &&
            Queued == EPunch::None && PunchTime <= MotionFor(CurrentPunch).CancelEnd)
        {
            bFeint = true;
            bReturningFeint = false;
            bLinkedStraight = false;
            bCounterAttempt = false;
            ShowResult(EDrillCue::Feint);
        }
    }
    bBlocking = bHeld;
}

void ABoxingFighter::AdvanceGuard(float Dt)
{
    GuardAge += Dt;
    GuardKick = FMath::Max(0.f, GuardKick - Dt / .14f);
    if (PunchTime >= 0.f || Rig->ChangingStance())
    {
        HighGuard = LowGuard = 0.f;
        return;
    }
    // Changing levels takes time, with a gap between the two protections.
    const float Rate = 9.f - 1.5f*Condition.Fatigue();
    HighGuard = FMath::FInterpConstantTo(HighGuard, bBlocking && !bBodyHeld ? 1.f : 0.f, Dt, Rate);
    LowGuard = FMath::FInterpConstantTo(LowGuard, bBlocking && bBodyHeld ? 1.f : 0.f, Dt, Rate);
    const float Kick = 3.f * FMath::Sin(PI * GuardKick);
    auto Cover = [&](USceneComponent* Hand, const FVector& Rest, float Side)
    {
        const FVector High(24 - Kick, 8.7f * Side, 53);
        const FVector Low(23 - Kick, 9.5f * Side, 23);
        Hand->SetRelativeLocation(Rig->InStance(Rest + (High - Rest) * HighGuard + (Low - Rest) * LowGuard));
    };
    Cover(LeadGlove, GuardPosition, -1);
    Cover(RearGlove, RearGuard, 1);
}

float ABoxingFighter::Deliver(ABoxingFighter& Receiver, const FVector& Sweep, float Dt,
    float Quality, bool bBody, bool bCounter)
{
    const FPunchMotion& Motion = MotionFor(CurrentPunch);
    const FVector Axis = GetActorForwardVector();
    const FVector Relative = FootVelocity - Receiver.FootVelocity;
    const float Reach = ActiveGlove()->GetRelativeLocation().X / Motion.Endpoint(bBody,Rig->Dimensions()).X;
    // Use the same extension curve as the rig's pelvis and chest drive.
    const float Drive = 1.f - FMath::Square(1.f-Extension);
    const float Transfer = FMath::Clamp(Drive + float(FVector::DotProduct(Axis, FootVelocity))/220.f,0.f,1.f);
    const BoxingCombat::FImpact Sample{Quality,float(Sweep.Size()/Dt),Reach,Rig->Plant(),
        FMath::Lerp(Extension,Drive,.42f),Transfer,float(FVector::DotProduct(Axis,Relative)),bCounter};
    const float Power = Condition.Impact(Motion,Rig->Dimensions(),Sample);
    Receiver.Condition.Receive(Power,bBody);
    // Hold only the receiving pose. Both input and punch clocks keep running.
    Receiver.ImpactHold = Power > .58f ? .015f : 0.f;
    return Power;
}

bool ABoxingFighter::CatchOnGuard(USceneComponent* Glove, const FVector& Goal, bool bBody,
    bool bCanCounter, float Dt)
{
    const float Cover = bBody ? LowGuard : HighGuard;
    if (Cover < .45f || PunchTime >= 0.f || Rig->ChangingStance() || Condition.Guard < .08f)
    {
        return false;
    }
    // Test the nearer glove along the sweep. A slip outside both gloves
    // remains a miss, even while the trigger is down.
    const FVector Start = Glove->GetComponentLocation();
    const FVector End = Glove->GetAttachParent()->GetComponentTransform().TransformPosition(Goal);
    const FVector Line = (End - Start).GetSafeNormal();
    double Nearest = TNumericLimits<double>::Max();
    for (const USceneComponent* Hand : {LeadGlove.Get(), RearGlove.Get()})
    {
        const FVector Center = Hand->GetComponentLocation();
        const double RadiusSquared = 18. * 18.;
        if (FVector::DistSquared(Center, FMath::ClosestPointOnSegment(Center, Start, End)) > RadiusSquared)
        {
            continue;
        }
        const FVector Offset = Center - Start;
        const double Along = FVector::DotProduct(Offset, Line);
        const double Chord = FMath::Sqrt(FMath::Max(0., RadiusSquared - Offset.SizeSquared() + Along * Along));
        Nearest = FMath::Min(Nearest, FMath::Max(0., Along - Chord));
    }
    if (Nearest > FVector::Distance(Start, End))
    {
        return false;
    }
    Glove->SetWorldLocation(Start + Line * Nearest);
    GuardKick = 1.f;
    const bool bFull = Cover >= .8f && Condition.Guard >= .26f;
    const bool bParry = bFull && GuardAge <= .16f;
    Condition.Guard = FMath::Max(0.f, Condition.Guard - (bParry ? .075f : bBody ? .22f : .165f));
    Condition.GuardRest = .38f;
    CounterRemaining = bParry && bCanCounter ? .46f : 0.f;
    if (!bFull)
    {
        // Transmit force through an incomplete shell without awarding a clean head hit.
        const float Shock = FMath::Clamp(float((End-Start).Size()/Dt)/520.f,.2f,1.f);
        Condition.Balance = FMath::Max(0.f,Condition.Balance-.10f*Shock);
        Condition.Spend(.045f*Shock);
    }
    ShowResult(bParry ? EDrillCue::Parried : !bFull ? EDrillCue::Partial :
        bBody ? EDrillCue::BlockedLow : EDrillCue::BlockedHigh);
    return true;
}

void ABoxingFighter::SwitchStance()
{
    bSwitchRequested = !bSwitchRequested;
}

void ABoxingFighter::BlendGuard()
{
    // The rig keeps physical left/right limbs. Only the lead and rear roles swap.
    const float Blend = Rig->SwitchBlend();
    const FVector NewLead = Rig->InStance(GuardPosition);
    const FVector NewRear = Rig->InStance(RearGuard);
    FVector OldLead = NewLead;
    FVector OldRear = NewRear;
    OldLead.Y *= -1;
    OldRear.Y *= -1;
    LeadGlove->SetRelativeLocation(FMath::Lerp(OldRear, NewLead, Blend));
    RearGlove->SetRelativeLocation(FMath::Lerp(OldLead, NewRear, Blend));
}

FString ABoxingFighter::GetStanceLabel() const
{
    if (Rig->ChangingStance())
    {
        return TEXT("SWITCHING");
    }
    FString Label = Rig->IsSouthpaw() ? TEXT("SOUTHPAW") : TEXT("ORTHODOX");
    if (HighGuard >= .8f || LowGuard >= .8f)
    {
        Label += HighGuard >= .8f ? TEXT("   /   HIGH") : TEXT("   /   LOW");
    }
    return Label;
}

void ABoxingFighter::SetBodyHeld(bool bHeld)
{
    bBodyHeld = bHeld;
}

void ABoxingFighter::PunchButton(EPunch Key, bool bPressed)
{
    if (!bPressed)
    {
        if (Pending == Key)
        {
            FlushPending();
        }
        return;
    }

    // Two overlapping, same-hand buttons form one uppercut in either order.
    // Releasing the first button or switching hands commits it immediately.
    if (Pending != EPunch::None && !IsUppercutPunch(Key) && Pending != Key &&
        IsRearPunch(Pending) == IsRearPunch(Key))
    {
        Pending = EPunch::None;
        RequestPunch(IsRearPunch(Key) ? EPunch::RearUppercut : EPunch::LeadUppercut, bPendingBody);
        return;
    }

    FlushPending();
    if (IsUppercutPunch(Key))
    {
        RequestPunch(Key, bBodyHeld);
        return;
    }
    Pending = Key;
    bPendingBody = bBodyHeld;
    ChordRemaining = ChordWindow;
}

void ABoxingFighter::FlushPending()
{
    if (Pending != EPunch::None)
    {
        RequestPunch(Pending, bPendingBody);
        Pending = EPunch::None;
    }
}

void ABoxingFighter::RequestPunch(EPunch Punch, bool bBody)
{
    if (Rig->ChangingStance() || bFeint)
    {
        if (Queued == EPunch::None)
        {
            Queued = Punch;
            bQueuedBody = bBody;
        }
        return;
    }
    if (PunchTime < 0.f)
    {
        BeginPunch(Punch, bBody);
        return;
    }
    // Buffer one opposite-hand follow-up. The one-two can be entered immediately.
    const bool bOneTwo = CurrentPunch == EPunch::Jab && Punch == EPunch::Straight;
    // Exhaustion stretches the previous recovery and the next windup. Accept the
    // same hand rhythm slightly earlier without speeding up either glove.
    const float BufferStart = MotionFor(CurrentPunch).Peak + .05f - .07f*Condition.Fatigue();
    if (Queued == EPunch::None && IsRearPunch(CurrentPunch) != IsRearPunch(Punch) &&
        (bOneTwo || PunchTime >= BufferStart))
    {
        Queued = Punch;
        bQueuedBody = bBody;
    }
}

void ABoxingFighter::BeginPunch(EPunch Punch, bool bBody)
{
    if (!bMovementDrill) Condition.Spend(MotionFor(Punch).Cost);
    bPunchFromGuard = HighGuard + LowGuard > 0.f;
    if (bPunchFromGuard)
    {
        RaisedLead = LeadGlove->GetRelativeLocation();
        RaisedRear = RearGlove->GetRelativeLocation();
        HighGuard = LowGuard = 0.f;
    }
    TurnCarry = 0.f;
    CarryDip = 0.f;
    PunchTime = 0.f;
    CurrentPunch = Punch;
    bBodyPunch = bBody;
    Queued = EPunch::None;
    bPunchConnected = false;
    bLinkedStraight = Punch == EPunch::Straight && LinkRemaining > 0.f;
    LinkRemaining = 0.f;
    bCounterAttempt = CounterRemaining > 0.f || (Opponent && Opponent->Condition.Exposed > 0.f && Opponent->Condition.Balance < .55f);
    CounterRemaining = 0.f;
}

USceneComponent* ABoxingFighter::ActiveGlove() const
{
    return IsRearPunch(CurrentPunch) ? RearGlove.Get() : LeadGlove.Get();
}

// Optional wall-clock samples. Exclude launch and screenshot work, and avoid
// Unreal's clamped simulation delta when reporting actual frame intervals.
void ABoxingFighter::RecordFrame()
{
    const double Now = FPlatformTime::Seconds();
    if (LastFrame == 0.)
    {
        WarmupEnd = Now + 15.;
    }
    if (LastFrame >= WarmupEnd)
    {
        FrameSamples.Add((Now - LastFrame) * 1000.);
        FocusSamples += FPlatformApplicationMisc::IsThisApplicationForeground() ? 1 : 0;
        GameMs += FPlatformTime::ToMilliseconds(GGameThreadTime);
        DrawMs += FPlatformTime::ToMilliseconds(GRenderThreadTime);
        PoseMs += LastPoseMs;
        if (GGPUFrameTime)
        {
            GpuMs += FPlatformTime::ToMilliseconds(GGPUFrameTime);
            ++GpuSamples;
        }
        if (Now - WarmupEnd >= 10.)
        {
            FrameSamples.Sort();
            const int32 Count = FrameSamples.Num();
            const int32 P95 = FMath::CeilToInt(Count * .95) - 1;
            UE_LOG(LogTemp, Display, TEXT("Gym performance: %d frames over %.2f s, %.1f FPS, median %.1f ms, p95 %.1f ms"),
                Count, Now - WarmupEnd, Count / (Now - WarmupEnd), FrameSamples[Count / 2], FrameSamples[P95]);
            UE_LOG(LogTemp, Display, TEXT("Gym timings: foreground %d/%d, average game %.2f ms, draw %.2f ms, poses %.2f ms, GPU %.2f ms (%d samples)"),
                FocusSamples, Count, GameMs/Count, DrawMs/Count, PoseMs/Count, GpuSamples ? GpuMs/GpuSamples : -1., GpuSamples);
            GameMs = DrawMs = PoseMs = GpuMs = 0.;
            FocusSamples = GpuSamples = 0;
            FrameSamples.Reset();
            WarmupEnd = Now;
        }
    }
    LastFrame = Now;
}

void ABoxingFighter::Tick(float DeltaSeconds)
{
    Super::Tick(DeltaSeconds);
    if (!Controller || !InputComponent || !IsValid(Opponent))
    {
        return;
    }

    if (PortraitFrame != INDEX_NONE)
    {
#if WITH_EDITOR
        if (PortraitFrame == 2)
        {
            // Wait for the mesh's shader permutation before grabbing stills.
            FAssetCompilingManager::Get().FinishAllCompilation();
        }
#endif
        ++PortraitFrame;
        if (PortraitFrame == 20)
        {
            for (ABoxingFighter* Model : {this, Opponent.Get()})
            {
                Model->Rig->Pose(Model->UpperBody->GetRelativeTransform(), FVector(9,0,155),
                    FVector(36,-23,103), FVector(31,24,101), EBoxingPunch::Jab, 0, 0, 0,
                    FVector::ZeroVector, false);
            }
        }
        return;
    }
    if (bMeasureFrames)
    {
        RecordFrame();
    }
    if (StickActions.Num() != 4) return;
    auto* Enhanced = CastChecked<UEnhancedInputComponent>(InputComponent.Get());
    auto Axis = [&](int32 Index) { return Enhanced->GetBoundActionValue(StickActions[Index]).Get<float>(); };
    const FVector2D Step = Stick(Axis(0), Axis(1), .18f);
    const FVector2D TargetLean = Stick(Axis(2), Axis(3), .22f);
    AdvanceDrill(DeltaSeconds, Step, TargetLean);
}

void ABoxingFighter::AdvanceDrill(float DeltaSeconds, FVector2D Step, FVector2D TargetLean)
{
    // One clock drives both fighters. Small steps preserve contact order at low frame rates.
    float Remaining = FMath::Min(DeltaSeconds, 0.25f);
    while (Remaining > UE_SMALL_NUMBER)
    {
        const float Dt = FMath::Min(Remaining, 1.f / 60.f);
        Remaining -= Dt;
        if (Pending != EPunch::None)
        {
            ChordRemaining -= Dt;
            if (ChordRemaining <= 0.f)
            {
                FlushPending();
            }
        }
        Condition.Tick(Dt, PunchTime >= 0.f, bBlocking, FootVelocity.Size2D(), Lean.Size());
        Opponent->Condition.Tick(Dt, PartnerTime >= 0.f, false, Opponent->FootVelocity.Size2D(), 0.f);
        FadeContact(Dt);
        Opponent->FadeContact(Dt);
        CounterRemaining = FMath::Max(0.f, CounterRemaining - Dt);
        ResultTime = FMath::Max(0.f, ResultTime - Dt);
        LinkRemaining = FMath::Max(0.f, LinkRemaining - Dt);
        // Once the glove lands, body momentum must not drag it through the target.
        USceneComponent* Glove = ActiveGlove();
        const FVector GloveBeforeStep = Glove->GetComponentLocation();
        const bool bReady = bSwitchRequested && PunchTime < 0.f && Pending == EPunch::None;
        if (bReady && FootVelocity.IsNearlyZero() && Rig->FeetReady())
        {
            bSwitchRequested = false;
            LinkRemaining = 0.f;
            Rig->SwapFeet();
        }
        const bool bSwitching = Rig->ChangingStance();
        MoveAndLean(Dt, bReady || bSwitching ? FVector2D::ZeroVector : Step, TargetLean);
        if (bPunchConnected && PunchTime >= 0.f && PunchTime < MotionFor(CurrentPunch).Peak)
        {
            Glove->SetWorldLocation(GloveBeforeStep);
        }
        AdvanceGuard(Dt);
        if (!bMovementDrill) AdvancePartner(Dt);
        AdvancePlayerPunch(Dt);
        Rig->Step(Dt, FootVelocity);
        if (bSwitching)
        {
            BlendGuard();
            if (!Rig->ChangingStance() && Queued != EPunch::None)
            {
                BeginPunch(Queued, bQueuedBody);
            }
        }
        Opponent->Rig->Step(Dt, Opponent->FootVelocity);
    }
    const double StartPose = bMeasureFrames ? FPlatformTime::Seconds() : 0.;
    UpdatePose();
    Opponent->UpdatePose();
    if (bMeasureFrames) LastPoseMs = (FPlatformTime::Seconds() - StartPose) * 1000.;
}

void ABoxingFighter::MoveAndLean(float DeltaSeconds, FVector2D Step, FVector2D TargetLean)
{
    const FVector Start = GetActorLocation();
    const FVector Direction(Step.X, -Step.Y, 0);
    const FPunchMotion& Motion = MotionFor(CurrentPunch);
    // Carry momentum into the punch, plant at extension and regain steering on recovery.
    const float Mobility = PunchTime < 0.f ? 1.f :
        FMath::Lerp(Motion.Mobility, 1.f, FMath::SmoothStep(Motion.Peak, Motion.Duration, PunchTime));
    FootVelocity = FBoxingFootwork::TravelVelocity(FootVelocity, Direction, GetActorForwardVector(), Mobility * (1.f-.12f*Condition.Fatigue()), DeltaSeconds);
    FVector Position = Start + FootVelocity * DeltaSeconds;
    const FVector Away = Position - Opponent->GetActorLocation();
    if (Away.SizeSquared2D() < FMath::Square(FighterSpacing))
    {
        Position = Opponent->GetActorLocation() + Away.GetSafeNormal2D() * FighterSpacing;
    }
    Position.X = FMath::Clamp(Position.X, -FighterLimit, FighterLimit);
    Position.Y = FMath::Clamp(Position.Y, -FighterLimit, FighterLimit);
    SetActorLocation(Position);
    FootVelocity = (Position - Start) / DeltaSeconds;
    MovePartner(DeltaSeconds);
    const FVector Facing = Opponent->GetActorLocation() - Position;
    if (PunchTime < 0.f || PunchTime >= Motion.Peak)
    {
        SetActorRotation(FMath::RInterpConstantTo(GetActorRotation(), Facing.Rotation(), DeltaSeconds, 440.f));
    }
    // Commit to the line of attack at the start of the tell. A sidestep can beat it.
    if (PartnerTime < 0.f)
    {
        Opponent->SetActorRotation(FMath::RInterpConstantTo(
            Opponent->GetActorRotation(), (-Facing).Rotation(), DeltaSeconds, 360.f));
    }

    // Reverse a full lateral slip to weave under a straight. The head remains a live target.
    RollLock = FMath::Max(0.f, RollLock - DeltaSeconds);
    RollTime = FMath::Max(0.f, RollTime - DeltaSeconds);
    if (!bMovementDrill && !Rig->ChangingStance() && PunchTime < 0.f && RollLock <= 0.f &&
        Lean.Y * TargetLean.Y < -.52 && Condition.Stamina > .09f)
    {
        RollTime = .24f;
        RollLock = .44f;
        Condition.Spend(.065f);
    }
    Lean = FMath::Vector2DInterpTo(Lean, TargetLean, DeltaSeconds, 13.f);
    const FVector LeanOffset = GetActorRotation().UnrotateVector(FVector(Lean.X, -Lean.Y, 0));
    const float Load = IsUppercutPunch(CurrentPunch) && PunchTime >= 0.f && PunchTime < Motion.Peak
        ? 8.f * FMath::Sin(PI * PunchTime / Motion.Peak) : 0.f;
    const float Settle = CarryDip * (1.f - FMath::SmoothStep(0.f, HandOverlap, PunchTime));
    const float Dip = Load + Settle + 19.f * FMath::Square(FMath::Sin(PI * RollTime / .24f)) + (bBodyPunch ? 10.f * Extension : 0.f);
    UpperBody->SetRelativeLocation(FVector(0, 0, 100 - Dip) + LeanOffset * 18.f);
    UpperBody->SetRelativeRotation(FRotator(-LeanOffset.X * 17.f, 0, LeanOffset.Y * 17.f));
}

void ABoxingFighter::TogglePartnerFootwork()
{
    bMobilePartner = !bMobilePartner;
    BackStep = 0.f;
    Opponent->FootVelocity = FVector::ZeroVector;
}

void ABoxingFighter::MovePartner(float Dt)
{
    if (!bMobilePartner)
    {
        return;
    }
    const FVector From = Opponent->GetActorLocation();
    const FVector Gap = From - GetActorLocation();
    const double Range = Gap.Size2D();
    const FVector Out = Gap.GetSafeNormal2D();
    const FVector Tangent(-Out.Y, Out.X, 0.);
    FVector Desired = FVector::ZeroVector;
    // Never retreat from a live counter or follow the player during a tell.
    // Leave a quarter second to plant the feet before the next exchange.
    if (PartnerTime < -.25f && CounterRemaining <= 0.f && Opponent->ContactTime <= 0.f)
    {
        const bool bRetreat = BackStep > 0.f && Range < 115.;
        const double Ideal = bRetreat ? 114. : Exchange == EExchange::Body ? 94. : 101.;
        const double Error = Ideal - Range;
        const double Radial = FMath::Abs(Error) < 2. ? 0. : FMath::Clamp(6.*Error, -97., 83.);
        const double Lateral = Range > 138. ? 0. :
            54. * CircleSide * FMath::SmoothStep(.34, .78, double(-PartnerTime));
        Desired = Out * Radial + Tangent * Lateral;
        // Escape a rope by turning along it instead of driving into the post.
        if (FMath::Max(FMath::Abs(From.X), FMath::Abs(From.Y)) > 214.)
        {
            const double Inside = FVector::DotProduct(Tangent, -From);
            if (FMath::Abs(Inside) > 36.)
            {
                Desired += Tangent * (FMath::Sign(Inside) * 72. - Lateral);
            }
        }
        BackStep = FMath::Max(0.f, BackStep - Dt);
    }
    FVector& Speed = Opponent->FootVelocity;
    Speed += (Desired - Speed).GetClampedToMaxSize(850. * Dt);
    FVector To = From + Speed * Dt;
    To.X = FMath::Clamp(To.X, -FighterLimit, FighterLimit);
    To.Y = FMath::Clamp(To.Y, -FighterLimit, FighterLimit);
    if (FVector::DistSquared2D(To, GetActorLocation()) < FMath::Square(FighterSpacing))
    {
        To = From;
    }
    Opponent->SetActorLocation(To);
    Speed = (To - From) / Dt;
}

void ABoxingFighter::AdvancePartner(float DeltaSeconds)
{
    if (PartnerTime < 0.f && GetDistanceTo(Opponent) > PartnerRange(*Opponent->Rig))
    {
        PartnerTime = -1.5f;
        return;
    }
    const float Previous = PartnerTime;
    PartnerTime += DeltaSeconds;
    if (PartnerTime < 0.f)
    {
        return;
    }

    const bool bCombo = Exchange == EExchange::OneTwo;
    const bool bBody = Exchange == EExchange::Body;
    if (bCombo && !bSecondShot && PartnerTime >= CrossStart)
    {
        bSecondShot = true;
        bPartnerConnected = false;
        Opponent->ReturningHand = Opponent->LeadGlove->GetRelativeLocation();
    }
    const bool bRear = bBody || bSecondShot;
    const EPunch Punch = bRear ? EPunch::Straight : EPunch::Jab;
    Opponent->CurrentPunch = Punch;
    USceneComponent* Glove = Opponent->ActiveGlove();
    const FVector Rest = bRear ? RearGuard : GuardPosition;
    const FVector Loaded = bBody ? FVector(17, 16, 36) : bSecondShot ? RearGuard : LoadedGlove;
    const float Start = bSecondShot ? CrossStart : Windup;
    const float Peak = Start + (bRear ? CrossDuration : .16f);
    const float End = Peak + Recovery;
    if (Previous < Start && PartnerTime >= Start)
        Opponent->Condition.Spend(MotionFor(Punch).Cost);
    const float Load = FMath::SmoothStep(0.f, Windup, PartnerTime);
    const float Recover = FMath::SmoothStep(Peak, End, PartnerTime);
    const float Travel = FMath::SmoothStep(Start, Peak, PartnerTime);
    Opponent->Extension = Travel * (1.f - Recover);
    if (bBody)
    {
        Opponent->UpperBody->SetRelativeLocation(FVector(0,0,100 - (6 * Load + 4 * Travel) * (1 - Recover)));
    }
    if (bRear)
    {
        const FVector Cover = FMath::Lerp(GuardPosition, FVector(19,-14,46), Opponent->Extension);
        Opponent->LeadGlove->SetRelativeLocation(bSecondShot ?
            FMath::Lerp(Opponent->ReturningHand, Cover, FMath::SmoothStep(Start, Start + .12f, PartnerTime)) : Cover);
    }
    if (PartnerTime < Start)
    {
        Glove->SetRelativeLocation(FMath::Lerp(Rest, Loaded, Load));
        return;
    }
    if (Previous < Peak)
    {
        const FPunchMotion& Profile = MotionFor(Punch);
        const FVector Goal = FMath::Lerp(Loaded,Profile.Endpoint(bBody,Opponent->Rig->Dimensions()),Travel);
        const FVector Sweep = Goal - Glove->GetRelativeLocation();
        const FVector Target = bBody ? UpperBody->GetComponentTransform().TransformPosition(FVector(5,0,17))
                                     : Head->GetComponentLocation();
        float Quality = 0.f;
        const float Active = Start + (Peak-Start)*Profile.ActiveStart/Profile.Peak;
        if (!bPartnerConnected && PartnerTime < Active)
        {
            Glove->SetRelativeLocation(Goal);
        }
        else if (!bPartnerConnected && CatchOnGuard(Glove, Goal, bBody, !bCombo || bSecondShot, DeltaSeconds))
        {
            bPartnerConnected = true;
        }
        else if (!bPartnerConnected && ExtendToTarget(Glove, Goal, Target, bBody ? 23. : 19., Quality))
        {
            bPartnerConnected = true;
            CounterRemaining = 0.f;
            LinkRemaining = 0.f;
            bLinkedStraight = false;
            const float Power = Opponent->Deliver(*this,Sweep,DeltaSeconds,Quality,bBody,Condition.Exposed>0.f);
            ShowContact(Red, Punch, bBody, Opponent->Rig->IsSouthpaw(), Power);
            ShowResult(bBody ? EDrillCue::TookBody : bRear ? EDrillCue::TookStraight : EDrillCue::TookJab);
        }
        Opponent->ReachPosition = Glove->GetRelativeLocation();
        if (PartnerTime >= Peak && !bPartnerConnected && (!bCombo || bSecondShot))
        {
            Opponent->Condition.Miss(Profile);
            CounterRemaining = CounterWindow;
        }
    }
    if (PartnerTime >= Peak)
    {
        Glove->SetRelativeLocation(FMath::Lerp(Opponent->ReachPosition, Rest, Recover));
    }
    if (PartnerTime >= End && (!bCombo || bSecondShot))
    {
        PartnerTime -= PartnerPeriod;
        bPartnerConnected = false;
        bSecondShot = false;
        if (bMobilePartner)
        {
            CircleSide *= -1.f;
            BackStep = .31f;
        }
        Exchange = Exchange == EExchange::Jab ? EExchange::OneTwo :
                   Exchange == EExchange::OneTwo ? EExchange::Body : EExchange::Jab;
    }
}

void ABoxingFighter::AdvancePlayerPunch(float DeltaSeconds)
{
    if (PunchTime < 0.f)
    {
        return;
    }
    const FPunchMotion& Motion = MotionFor(CurrentPunch);
    USceneComponent* Glove = ActiveGlove();
    if (bFeint)
    {
        // Give even a very short tap a visible shoulder tell, then rewind the same arc.
        const float Tell = Motion.Peak * .34f;
        if (!bReturningFeint && PunchTime < Tell) PunchTime = FMath::Min(Tell,PunchTime+DeltaSeconds);
        else { bReturningFeint = true; PunchTime = FMath::Max(0.f,PunchTime-DeltaSeconds*.82f); }
        Extension = FMath::SmoothStep(0.f,Motion.Peak,PunchTime);
        FVector Point = Rig->InStance(PunchPath(CurrentPunch,bBodyPunch,Extension,Rig->Dimensions()));
        if (bPunchFromGuard)
            Point += ((IsRearPunch(CurrentPunch) ? RaisedRear : RaisedLead)-Rig->InStance(Motion.Guard))*(1.f-Extension);
        Glove->SetRelativeLocation(Point);
        if (PunchTime <= 0.f)
        {
            if (bPunchFromGuard)
            {
                HighGuard = RaisedLead.Z > 38. ? 1.f : 0.f;
                LowGuard = 1.f-HighGuard;
            }
            bFeint = false;
            PunchTime = -1.f;
            if (Queued != EPunch::None) BeginPunch(Queued,bQueuedBody);
        }
        return;
    }
    const float PreviousTime = PunchTime;
    // Snap the jab back to guard faster when the other hand is ready to go.
    const bool bChain = Queued != EPunch::None;
    const float ChainRate = CurrentPunch == EPunch::Jab ? 1.65f : 1.25f;
    const float ReturnRate = bChain && PreviousTime >= Motion.Peak ? ChainRate : 1.f;
    PunchTime += DeltaSeconds * ReturnRate * (1.f - Condition.Fatigue() * (PreviousTime < Motion.Peak ? .10f : .19f));
    if (PreviousTime < Motion.Peak)
    {
        Extension = FMath::SmoothStep(0.f, Motion.Peak, PunchTime);
        FVector Goal = Rig->InStance(PunchPath(CurrentPunch, bBodyPunch, Extension, Rig->Dimensions()));
        if (bPunchFromGuard)
        {
            const FVector From = IsRearPunch(CurrentPunch) ? RaisedRear : RaisedLead;
            Goal += (From - Rig->InStance(Motion.Guard)) * (1.f - Extension);
        }
        const FVector Target = bBodyPunch
            ? Opponent->UpperBody->GetComponentTransform().TransformPosition(FVector(5, 0, 17))
            : Opponent->Head->GetComponentLocation();
        float Quality = 0.f;
        const FVector Sweep = Goal - Glove->GetRelativeLocation();
        if (!bPunchConnected && !Motion.Active(PreviousTime,PunchTime))
        {
            Glove->SetRelativeLocation(Goal);
        }
        else if (!bPunchConnected && ExtendToTarget(Glove, Goal, Target, bBodyPunch ? 23. : 19., Quality))
        {
            bPunchConnected = true;
            LastHit = CurrentPunch;
            bLastSouthpaw = Rig->IsSouthpaw();
            bLastBody = bBodyPunch;
            ContactNormal = (Glove->GetComponentLocation() - Target).GetSafeNormal();
            LastPower = Deliver(*Opponent,Sweep,DeltaSeconds,Quality,bBodyPunch,bCounterAttempt);
            bGlancing = Quality < .55f;
            Opponent->ShowContact(bCounterAttempt ? Mint : Gold, CurrentPunch, bBodyPunch, bLastSouthpaw, LastPower);
            EDrillCue Result = EDrillCue::Landed;
            if (CurrentPunch == EPunch::Jab)
            {
                LinkRemaining = .44f;
            }
            else if (CurrentPunch == EPunch::Straight)
            {
                Result = bLinkedStraight ? EDrillCue::OneTwo : EDrillCue::StraightLanded;
            }
            else
            {
                Result = IsHookPunch(CurrentPunch) ? EDrillCue::HookLanded : EDrillCue::UppercutLanded;
            }
            ShowResult(bCounterAttempt ? EDrillCue::CounterLanded : Result);
        }
        if (bPunchConnected && !bBodyPunch)
        {
            // Follow only the short recoil before peak extension. Do not pull
            // the glove after a moving target once recovery has started.
            const FVector Follow = Target + ContactNormal * 19. - Glove->GetComponentLocation();
            Glove->SetWorldLocation(Glove->GetComponentLocation() + Follow.GetClampedToMaxSize(210.f * DeltaSeconds));
        }
        ReachPosition = Glove->GetRelativeLocation();
        if (PunchTime >= Motion.Peak && !bPunchConnected)
        {
            if (!bMovementDrill) Condition.Miss(Motion);
            ShowResult(EDrillCue::Missed);
        }
    }

    if (PunchTime >= Motion.Peak)
    {
        Extension = 1.f - FMath::SmoothStep(Motion.Peak, Motion.Duration, PunchTime);
        // Retract along a tighter path and bring the hand up beside the cheek.
        FVector Return = FMath::Lerp(Rig->InStance(Motion.Guard), ReachPosition, Extension);
        const float Arc = 4 * Extension * (1 - Extension);
        Return.Z += (bBodyPunch ? 7 : 3) * Arc;
        Return.Y += Rig->InStance(FVector(0, IsRearPunch(CurrentPunch) ? 4 : -4, 0)).Y * Arc;
        Glove->SetRelativeLocation(Return);
    }
    const bool bRear = IsRearPunch(CurrentPunch);
    USceneComponent* CoverHand = bRear ? LeadGlove.Get() : RearGlove.Get();
    const FVector CoverGuard = bRear ? GuardPosition : RearGuard;
    const FVector Cheek = bRear ? FVector(19, -14, 46) : FVector(17, 14, 46);
    FVector Cover = Rig->InStance(FMath::Lerp(CoverGuard, Cheek, Extension));
    if (TurnCarry > 0.f && PunchTime < HandOverlap)
    {
        Cover = FMath::Lerp(ReturningHand, Cover, FMath::SmoothStep(0.f, HandOverlap, PunchTime));
    }
    if (bPunchFromGuard && PunchTime < Motion.Peak)
    {
        Cover = FMath::Lerp(bRear ? RaisedLead : RaisedRear, Cover, Extension);
    }
    CoverHand->SetRelativeLocation(Cover);
    if (bChain && PunchTime >= Motion.Duration - HandOverlap && PunchTime < Motion.Duration)
    {
        // The next shoulder takes over before the returning glove reaches guard.
        ReturningHand = Glove->GetRelativeLocation();
        const float Carry = Extension;
        const float Dip = bBodyPunch ? 10.f * Carry : 0.f;
        BeginPunch(Queued, bQueuedBody);
        TurnCarry = FMath::Min(1.f, 2.5f * Carry);
        CarryDip = Dip;
        Extension = 0.f;
    }
    else if (PunchTime >= Motion.Duration)
    {
        PunchTime = -1.f;
        TurnCarry = 0.f;
        CarryDip = 0.f;
        if (Queued != EPunch::None)
        {
            BeginPunch(Queued, bQueuedBody);
        }
    }
}

void ABoxingFighter::ShowResult(EDrillCue Result)
{
    LastResult = Result;
    ResultTime = 0.6f;
}

EDrillCue ABoxingFighter::GetDrillCue() const
{
    if (!IsValid(Opponent))
    {
        return EDrillCue::None;
    }
    if (PartnerTime >= 0.f && !bPartnerConnected)
    {
        if (Exchange == EExchange::OneTwo && PartnerTime < CrossStart + CrossDuration)
        {
            return bSecondShot ? EDrillCue::StraightIncoming : EDrillCue::OneTwoIncoming;
        }
        if (Exchange == EExchange::Body && PartnerTime < Windup + CrossDuration)
        {
            return EDrillCue::BodyIncoming;
        }
        if (Exchange == EExchange::Jab && PartnerTime < FullReach)
        {
            return EDrillCue::Slip;
        }
    }
    if (ResultTime > .45f && LastResult == EDrillCue::Parried) return LastResult;
    if (CounterRemaining > 0.f)
    {
        return EDrillCue::CounterNow;
    }
    if (ResultTime > 0.f)
    {
        return LastResult;
    }
    return !bMovementDrill && !bMobilePartner && GetDistanceTo(Opponent) > PartnerRange(*Opponent->Rig) ? EDrillCue::StepCloser : EDrillCue::None;
}

FString ABoxingFighter::GetContactLabel() const
{
    FString Label;
    switch (LastHit)
    {
    case EPunch::Jab: Label = TEXT("1  JAB"); break;
    case EPunch::Straight: Label = TEXT("2  STRAIGHT"); break;
    case EPunch::LeadHook: Label = bLastSouthpaw ? TEXT("3  RIGHT HOOK") : TEXT("3  LEFT HOOK"); break;
    case EPunch::RearHook: Label = bLastSouthpaw ? TEXT("4  LEFT HOOK") : TEXT("4  RIGHT HOOK"); break;
    case EPunch::LeadUppercut: Label = bLastSouthpaw ? TEXT("5  RIGHT UPPERCUT") : TEXT("5  LEFT UPPERCUT"); break;
    case EPunch::RearUppercut: Label = bLastSouthpaw ? TEXT("6  LEFT UPPERCUT") : TEXT("6  RIGHT UPPERCUT"); break;
    default: return FString();
    }
    if (LastResult == EDrillCue::OneTwo)
    {
        Label = TEXT("ONE-TWO LANDED");
    }
    if (LastResult == EDrillCue::CounterLanded)
    {
        Label = TEXT("COUNTER  ") + Label;
    }
    return Label + (bLastBody ? TEXT("  /  BODY") : TEXT("  /  HEAD"));
}

void ABoxingDrillHUD::DrawHUD()
{
    Super::DrawHUD();
    if (FParse::Param(FCommandLine::Get(), TEXT("BoxingPortrait"))) return;
    const auto* Fighter = Cast<ABoxingFighter>(GetOwningPawn());
    if (!Fighter || !Canvas)
    {
        return;
    }

    const float Unit = FMath::Clamp(Canvas->SizeY / 720.f, .7f, 2.f);
    const FString Stance = Fighter->GetStanceLabel();
    UFont* SmallFont = GEngine->GetMediumFont();
    float StanceWidth, StanceHeight;
    GetTextSize(Stance, StanceWidth, StanceHeight, SmallFont, Unit);
    const float Bottom = Canvas->SizeY - 25 * Unit - StanceHeight;
    DrawRect(FLinearColor(.01f, .016f, .025f, .84f), 20 * Unit, Bottom - 6 * Unit,
             StanceWidth + 22 * Unit, StanceHeight + 12 * Unit);
    DrawRect(FLinearColor(.06f, .48f, .96f), 20 * Unit, Bottom - 6 * Unit, 3 * Unit, StanceHeight + 12 * Unit);
    DrawText(Stance, FLinearColor::White, 32 * Unit, Bottom, SmallFont, Unit);
    const FString PartnerLabel = Fighter->IsMovementDrill()
        ? (Fighter->IsPartnerMoving() ? TEXT("FOOTWORK  /  MOVING") : TEXT("FOOTWORK  /  FIXED"))
        : (Fighter->IsPartnerMoving() ? TEXT("MOVING PARTNER") : TEXT("FIXED PARTNER"));
    float TextWidth, TextHeight;
    GetTextSize(PartnerLabel, TextWidth, TextHeight, SmallFont, Unit);
    const float Right = Canvas->SizeX - 20 * Unit;
    DrawRect(FLinearColor(.01f,.016f,.025f,.84f), Right - TextWidth - 22 * Unit, Bottom - 6 * Unit,
             TextWidth + 22 * Unit, TextHeight + 12 * Unit);
    DrawRect(Red, Right - 3 * Unit, Bottom - 6 * Unit, 3 * Unit, TextHeight + 12 * Unit);
    DrawText(PartnerLabel, FLinearColor::White, Right - TextWidth - 12 * Unit, Bottom, SmallFont, Unit);
    if (!Fighter->IsMovementDrill())
    {
        const auto& State = Fighter->Condition;
        const float X0 = 20*Unit, Y0 = 17*Unit;
        DrawRect(FLinearColor(.006f,.012f,.022f,.87f), X0,Y0,232*Unit,83*Unit);
        auto Meter = [&](int32 Row, const TCHAR* Name, float Value, FLinearColor Tint)
        {
            const float Y0Row = Y0+(10+22*Row)*Unit;
            DrawText(Name,FLinearColor::White,X0+12*Unit,Y0Row,SmallFont,Unit);
            DrawRect(FLinearColor(.10f,.12f,.14f),X0+92*Unit,Y0Row+5*Unit,126*Unit,6*Unit);
            DrawRect(Value < .26f ? Red : Tint,X0+92*Unit,Y0Row+5*Unit,126*Unit*Value,6*Unit);
        };
        Meter(0,TEXT("STAMINA"),State.Stamina,Mint);
        Meter(1,TEXT("GUARD"),State.Guard,FLinearColor(.2f,.55f,1.f));
        Meter(2,TEXT("BALANCE"),State.Balance,Gold);
        if (Fighter->ResultTime > 0.f && Fighter->LastHit != EBoxingPunch::None &&
            Fighter->LastResult >= EDrillCue::Landed && Fighter->LastResult < EDrillCue::Missed)
        {
            const FString Impact = FString::Printf(TEXT("%s  /  %d"), Fighter->bGlancing ?
                TEXT("GLANCING") : TEXT("CLEAN"), FMath::RoundToInt(Fighter->LastPower*100));
            DrawRect(FLinearColor(.006f,.012f,.022f,.87f), X0,Y0+87*Unit,152*Unit,27*Unit);
            DrawText(Impact, Gold,X0+12*Unit,Y0+92*Unit,SmallFont,Unit);
        }
    }
    FString Label;
    FLinearColor Color = FLinearColor::White;
    switch (Fighter->GetDrillCue())
    {
    case EDrillCue::Feint: Label = TEXT("FEINT"); break;
    case EDrillCue::Partial: Label = TEXT("PARTIAL GUARD"); Color = Gold; break;
    case EDrillCue::Parried: Label = TEXT("PARRIED"); Color = Mint; break;
    case EDrillCue::StepCloser:
        Label = TEXT("STEP CLOSER");
        break;
    case EDrillCue::Slip:
        Label = TEXT("SLIP");
        Color = Gold;
        break;
    case EDrillCue::OneTwoIncoming:
        Label = TEXT("ONE-TWO");
        Color = Gold;
        break;
    case EDrillCue::StraightIncoming:
        Label = TEXT("STRAIGHT");
        Color = Gold;
        break;
    case EDrillCue::BodyIncoming:
        Label = TEXT("BODY SHOT");
        Color = Gold;
        break;
    case EDrillCue::BlockedHigh:
    case EDrillCue::BlockedLow:
        Label = Fighter->GetDrillCue() == EDrillCue::BlockedHigh ? TEXT("BLOCKED HIGH") : TEXT("BLOCKED LOW");
        Color = FLinearColor(.42f,.84f,1.f);
        break;
    case EDrillCue::TookStraight:
    case EDrillCue::TookBody:
        Label = Fighter->GetDrillCue() == EDrillCue::TookBody ? TEXT("TOOK A BODY SHOT") : TEXT("TOOK A STRAIGHT");
        Color = FLinearColor(1.f,.36f,.28f);
        break;
    case EDrillCue::CounterNow:
        Label = TEXT("COUNTER NOW");
        Color = Mint;
        break;
    case EDrillCue::TookJab:
        Label = TEXT("TOOK A JAB");
        Color = FLinearColor(1.f, 0.36f, 0.28f);
        break;
    case EDrillCue::Landed:
    case EDrillCue::StraightLanded:
    case EDrillCue::HookLanded:
    case EDrillCue::UppercutLanded:
    case EDrillCue::OneTwo:
        Label = Fighter->GetContactLabel();
        Color = Gold;
        break;
    case EDrillCue::CounterLanded:
        Label = Fighter->GetContactLabel();
        Color = Mint;
        break;
    case EDrillCue::Missed:
        Label = TEXT("MISSED");
        break;
    case EDrillCue::None:
        return;
    }

    UFont* Font = GEngine->GetLargeFont();
    const float Scale = FMath::Clamp(Canvas->SizeY / 460.f, 1.f, 3.f);
    float Width, Height;
    GetTextSize(Label, Width, Height, Font, Scale);
    const float X = (Canvas->SizeX - Width) * 0.5f;
    // Share the stance baseline, leaving the gym sign and guard unobstructed.
    const float Y = Bottom + (StanceHeight - Height) * .5f;
    DrawRect(FLinearColor(.01f, .016f, .025f, .92f), X - 14 * Scale, Y - 5 * Scale,
             Width + 28 * Scale, Height + 10 * Scale);
    DrawRect(Color, X - 14 * Scale, Y - 5 * Scale, 2.5f * Scale, Height + 10 * Scale);
    DrawText(Label, Color, X, Y, Font, Scale);
}

ABoxingGymMode::ABoxingGymMode()
{
    DefaultPawnClass = ABoxingFighter::StaticClass();
    HUDClass = ABoxingDrillHUD::StaticClass();
}

void ABoxingGymMode::RestartPlayer(AController* NewPlayer)
{
    if (!IsValid(NewPlayer))
    {
        return;
    }
    if (!IsValid(PracticePartner))
    {
        PracticePartner = GetWorld()->SpawnActor<ABoxingFighter>(FVector(50, 0, 0), FRotator(0, 180, 0));
    }
    RestartPlayerAtTransform(NewPlayer, FTransform(FRotator::ZeroRotator, FVector(-50, 0, 0)));
    if (auto* Fighter = Cast<ABoxingFighter>(NewPlayer->GetPawn()); Fighter && PracticePartner)
    {
        Fighter->SetOpponent(PracticePartner);
    }
}

void ABoxingGymMode::BeginPlay()
{
    Super::BeginPlay();
#if PLATFORM_MAC
    UWorld* World = GetWorld();
    // Apply after user settings load, and leave the editor and lower limits alone.
    if (World->WorldType == EWorldType::Game && (GEngine->GetMaxFPS() <= 0.f || GEngine->GetMaxFPS() > 30.f))
    {
        GEngine->SetMaxFPS(30.f);
    }
#endif
    BuildGym();
}
