#include "BoxingGymMode.h"
#include "BoxerRig.h"

#include "Camera/CameraComponent.h"
#include "Components/DirectionalLightComponent.h"
#include "Components/InputComponent.h"
#include "Components/StaticMeshComponent.h"
#include "Engine/Canvas.h"
#include "Engine/DirectionalLight.h"
#include "Engine/Engine.h"
#include "Engine/StaticMesh.h"
#include "Engine/StaticMeshActor.h"
#include "Engine/World.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "Modules/ModuleManager.h"

IMPLEMENT_PRIMARY_GAME_MODULE(FDefaultGameModuleImpl, BoxingDev, "BoxingDev");

namespace
{
constexpr float FighterLimit = 264.f;
constexpr float FighterSpacing = 76.f;
constexpr float PartnerRange = 114.f;
constexpr float Windup = 0.48f;
constexpr float FullReach = Windup + 0.16f;
constexpr float ReturnToGuard = FullReach + 0.32f;
constexpr float PartnerPeriod = 2.5f;
constexpr float CounterWindow = 0.65f;
const FVector LoadedGlove(23, -14, 47);
const FVector ExtendedGlove(89, 0, 55);
const FVector GuardPosition(31, -14, 38);
struct FPunchMotion
{
    FVector Guard;
    FVector Target;
    float Peak;
    float Duration;
    float Mobility;
};

using EPunch = EBoxingPunch;
DECLARE_DELEGATE_TwoParams(FPunchButtonDelegate, EPunch, bool);
DECLARE_DELEGATE_OneParam(FBodyButtonDelegate, bool);

constexpr float ChordWindow = .045f;
const FVector RearGuard(23, 14, 41);

const FPunchMotion& MotionFor(EPunch Punch)
{
    static const FPunchMotion Jab{GuardPosition, ExtendedGlove, .12f, .34f, .18f};
    static const FPunchMotion Straight{RearGuard, FVector(92, 0, 55), .18f, .48f, .08f};
    static const FPunchMotion LeftHook{GuardPosition, FVector(81, -4, 54), .19f, .46f, .13f};
    static const FPunchMotion RightHook{RearGuard, FVector(82, 4, 54), .22f, .52f, .07f};
    static const FPunchMotion LeftUpper{GuardPosition, FVector(76, -3, 55), .20f, .48f, .09f};
    static const FPunchMotion RightUpper{RearGuard, FVector(77, 3, 55), .23f, .53f, .06f};
    switch (Punch)
    {
    case EPunch::Straight: return Straight;
    case EPunch::LeftHook: return LeftHook;
    case EPunch::RightHook: return RightHook;
    case EPunch::LeftUppercut: return LeftUpper;
    case EPunch::RightUppercut: return RightUpper;
    default: return Jab;
    }
}

FVector PunchPath(EPunch Punch, bool bBody, float Alpha)
{
    const FPunchMotion& Motion = MotionFor(Punch);
    FVector Target = Motion.Target;
    if (bBody)
    {
        // The knees lower the upper body by another ten centimetres.
        Target.Z = 27;
    }
    FVector Point = FMath::Lerp(Motion.Guard, Target, Alpha);
    const float Arc = 4.f * Alpha * (1.f - Alpha);
    if (IsHookPunch(Punch))
    {
        Point.Y += (IsRearPunch(Punch) ? 31 : -31) * Arc;
        Point.X += 9 * Arc;
        Point.Z += (bBody ? -7 : 7) * Arc;
    }
    else if (IsUppercutPunch(Punch))
    {
        Point.Z -= (bBody ? 23 : 29) * Arc;
        Point.X += 10 * Arc;
    }
    return Point;
}

const FLinearColor Blue(0.03f, 0.32f, 0.8f);
const FLinearColor Red(0.74f, 0.07f, 0.045f);
const FLinearColor Gold(1.f, 0.63f, 0.1f);
const FLinearColor Mint(0.1f, 1.f, 0.64f);

// Sweep the glove to first contact, then recover from there even at close range.
bool ExtendToTarget(USceneComponent* Glove, const FVector& Destination, const FVector& Center, double Radius)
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
    Glove->SetRelativeLocation(Start + Line * FMath::Max(0., Projection - HalfChord));
    return true;
}

void SetShape(UStaticMeshComponent* Mesh, const TCHAR* Path, const FVector& Size)
{
    Mesh->SetStaticMesh(LoadObject<UStaticMesh>(nullptr, Path));
    Mesh->SetRelativeScale3D(Size / 100.f);
    Mesh->SetCollisionEnabled(ECollisionEnabled::NoCollision);
}

UMaterialInstanceDynamic* SetColor(UStaticMeshComponent* Mesh, FLinearColor Color)
{
    auto* Base = LoadObject<UMaterialInterface>(
        nullptr, TEXT("/Engine/BasicShapes/BasicShapeMaterial.BasicShapeMaterial"));
    auto* Material = Mesh->CreateDynamicMaterialInstance(0, Base);
    if (Material)
    {
        Material->SetVectorParameterValue(TEXT("Color"), Color);
    }
    return Material;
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

void Box(UWorld* World, FVector Position, FVector Size, FLinearColor Color)
{
    auto* Actor = World->SpawnActor<AStaticMeshActor>(Position, FRotator::ZeroRotator);
    if (Actor)
    {
        UStaticMeshComponent* Mesh = Actor->GetStaticMeshComponent();
        Mesh->SetMobility(EComponentMobility::Movable);
        SetShape(Mesh, TEXT("/Engine/BasicShapes/Cube.Cube"), Size);
        SetColor(Mesh, Color);
    }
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
    Head->SetRelativeLocation(FVector(9, 0, 55));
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
    Rig->Build();
    UpdatePose();
}

void ABoxingFighter::UpdatePose()
{
    const FTransform& Body = UpperBody->GetRelativeTransform();
    Rig->Pose(Body, Body.TransformPosition(Head->GetRelativeLocation()),
        Body.TransformPosition(LeadGlove->GetRelativeLocation()),
        Body.TransformPosition(RearGlove->GetRelativeLocation()),
        CurrentPunch, Extension, 100.f - Body.GetLocation().Z,
        FMath::Max(0.f, ContactTime / 0.18f), bBodyImpact);
}

void ABoxingFighter::SetOpponent(ABoxingFighter* Other)
{
    Opponent = Other;
    Other->SetActorTickEnabled(false);
    Other->LeadGlove->SetRelativeLocation(GuardPosition);
    Other->Rig->SetRedCorner();
    Other->UpdatePose();
}

void ABoxingFighter::ShowContact(FLinearColor Color, bool bBody)
{
    bBodyImpact = bBody;
    if (bBody)
    {
        Head->SetRelativeLocation(FVector(13, 0, 50));
    }
    ContactTime = 0.18f;
    Rig->SetImpactColor(Color);
}

void ABoxingFighter::FadeContact(float DeltaSeconds)
{
    if (ContactTime > 0.f)
    {
        ContactTime -= DeltaSeconds;
        if (bBodyImpact)
        {
            const float Fold = FMath::Max(0.f, ContactTime / .18f);
            Head->SetRelativeLocation(FVector(9 + 4 * Fold, 0, 55 - 5 * Fold));
        }
        if (ContactTime <= 0.f)
        {
            Rig->SetImpactColor(FLinearColor(.93f, .84f, .64f));
        }
    }
}

void ABoxingFighter::CalcCamera(float DeltaSeconds, FMinimalViewInfo& OutResult)
{
    RingsideCamera->GetCameraView(DeltaSeconds, OutResult);
    const FVector Separation = IsValid(Opponent) ? Opponent->GetActorLocation() - GetActorLocation()
                                                : FVector::ZeroVector;
    const FVector Center = GetActorLocation() + Separation * 0.5;
    const double Pullback = FMath::Max(0., Separation.Size2D() - 120.);
    OutResult.Location = Center + FVector(0, 410 + Pullback * .82, 240 + Pullback * .62);
    OutResult.Rotation = (Center + FVector(0, 0, 85) - OutResult.Location).Rotation();
}

void ABoxingFighter::SetupPlayerInputComponent(UInputComponent* Input)
{
    Super::SetupPlayerInputComponent(Input);
    Input->BindAxis(TEXT("StepHorizontal"));
    Input->BindAxis(TEXT("StepVertical"));
    Input->BindAxis(TEXT("LeanHorizontal"));
    Input->BindAxis(TEXT("LeanVertical"));
    auto BindPunch = [this, Input](FName Action, EPunch Punch)
    {
        Input->BindAction<FPunchButtonDelegate>(Action, IE_Pressed, this, &ABoxingFighter::PunchButton, Punch, true);
        Input->BindAction<FPunchButtonDelegate>(Action, IE_Released, this, &ABoxingFighter::PunchButton, Punch, false);
    };
    BindPunch(TEXT("Jab"), EPunch::Jab);
    BindPunch(TEXT("RearStraight"), EPunch::Straight);
    BindPunch(TEXT("LeftHook"), EPunch::LeftHook);
    BindPunch(TEXT("RightHook"), EPunch::RightHook);
    BindPunch(TEXT("LeftUppercut"), EPunch::LeftUppercut);
    BindPunch(TEXT("RightUppercut"), EPunch::RightUppercut);
    Input->BindAction<FBodyButtonDelegate>(TEXT("BodyShot"), IE_Pressed, this, &ABoxingFighter::SetBodyHeld, true);
    Input->BindAction<FBodyButtonDelegate>(TEXT("BodyShot"), IE_Released, this, &ABoxingFighter::SetBodyHeld, false);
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
        RequestPunch(IsRearPunch(Key) ? EPunch::RightUppercut : EPunch::LeftUppercut, bPendingBody);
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
    if (PunchTime < 0.f)
    {
        BeginPunch(Punch, bBody);
        return;
    }
    // Buffer one opposite-hand follow-up. The jab can link immediately into a straight.
    const bool bOneTwo = CurrentPunch == EPunch::Jab && Punch == EPunch::Straight;
    if (Queued == EPunch::None && IsRearPunch(CurrentPunch) != IsRearPunch(Punch) &&
        (bOneTwo || PunchTime >= MotionFor(CurrentPunch).Duration - .16f))
    {
        Queued = Punch;
        bQueuedBody = bBody;
    }
}

void ABoxingFighter::BeginPunch(EPunch Punch, bool bBody)
{
    PunchTime = 0.f;
    CurrentPunch = Punch;
    bBodyPunch = bBody;
    Queued = EPunch::None;
    bPunchConnected = false;
    bLinkedStraight = Punch == EPunch::Straight && LinkRemaining > 0.f;
    LinkRemaining = 0.f;
    bCounterAttempt = CounterRemaining > 0.f;
    CounterRemaining = 0.f;
}

USceneComponent* ABoxingFighter::ActiveGlove() const
{
    return IsRearPunch(CurrentPunch) ? RearGlove.Get() : LeadGlove.Get();
}

void ABoxingFighter::Tick(float DeltaSeconds)
{
    Super::Tick(DeltaSeconds);
    if (!Controller || !InputComponent || !IsValid(Opponent))
    {
        return;
    }

    const FVector2D Step = Stick(InputComponent->GetAxisValue(TEXT("StepHorizontal")),
        InputComponent->GetAxisValue(TEXT("StepVertical")), 0.18f);
    const FVector2D TargetLean = Stick(InputComponent->GetAxisValue(TEXT("LeanHorizontal")),
        InputComponent->GetAxisValue(TEXT("LeanVertical")), 0.22f);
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
        FadeContact(Dt);
        Opponent->FadeContact(Dt);
        CounterRemaining = FMath::Max(0.f, CounterRemaining - Dt);
        ResultTime = FMath::Max(0.f, ResultTime - Dt);
        LinkRemaining = FMath::Max(0.f, LinkRemaining - Dt);
        // Once the glove lands, body momentum must not drag it through the target.
        USceneComponent* Glove = ActiveGlove();
        const FVector GloveBeforeStep = Glove->GetComponentLocation();
        MoveAndLean(Dt, Step, TargetLean);
        if (bPunchConnected && PunchTime >= 0.f && PunchTime < MotionFor(CurrentPunch).Peak)
        {
            Glove->SetWorldLocation(GloveBeforeStep);
        }
        AdvancePartner(Dt);
        AdvancePlayerPunch(Dt);
        Rig->Step(Dt, FootVelocity);
        Opponent->Rig->Step(Dt, FVector::ZeroVector);
    }
    UpdatePose();
    Opponent->UpdatePose();
}

void ABoxingFighter::MoveAndLean(float DeltaSeconds, FVector2D Step, FVector2D TargetLean)
{
    const FVector Start = GetActorLocation();
    const FVector Direction(Step.X, -Step.Y, 0);
    const double Forward = FVector::DotProduct(GetActorForwardVector(), Direction.GetSafeNormal());
    const double Speed = 128. + FMath::Abs(Forward) * (Forward >= 0 ? 32. : 12.);
    const FPunchMotion& Motion = MotionFor(CurrentPunch);
    // Carry momentum into the punch, plant at extension and regain steering on recovery.
    const float Mobility = PunchTime < 0.f ? 1.f :
        FMath::Lerp(Motion.Mobility, 1.f, FMath::SmoothStep(Motion.Peak, Motion.Duration, PunchTime));
    const FVector Desired = Direction * Speed * Mobility;
    const float Acceleration = Desired.SizeSquared() < FootVelocity.SizeSquared() ? 1800.f : 1250.f;
    FootVelocity += (Desired - FootVelocity).GetClampedToMaxSize(Acceleration * DeltaSeconds);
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
    const FVector Facing = Opponent->GetActorLocation() - Position;
    if (PunchTime < 0.f || PunchTime >= Motion.Peak)
    {
        SetActorRotation(FMath::RInterpConstantTo(GetActorRotation(), Facing.Rotation(), DeltaSeconds, 440.f));
    }
    // Commit to the line of attack at the start of the tell. A sidestep can beat it.
    if (PartnerTime < 0.f)
    {
        Opponent->SetActorRotation(FRotator(0, (-Facing).Rotation().Yaw, 0));
    }

    Lean = FMath::Vector2DInterpTo(Lean, TargetLean, DeltaSeconds, 13.f);
    const FVector LeanOffset = GetActorRotation().UnrotateVector(FVector(Lean.X, -Lean.Y, 0));
    const float Load = IsUppercutPunch(CurrentPunch) && PunchTime >= 0.f && PunchTime < Motion.Peak
        ? 8.f * FMath::Sin(PI * PunchTime / Motion.Peak) : 0.f;
    const float Dip = Load + (bBodyPunch ? 10.f * Extension : 0.f);
    UpperBody->SetRelativeLocation(FVector(0, 0, 100 - Dip) + LeanOffset * 18.f);
    UpperBody->SetRelativeRotation(FRotator(-LeanOffset.X * 17.f, 0, LeanOffset.Y * 17.f));
}

void ABoxingFighter::AdvancePartner(float DeltaSeconds)
{
    if (PartnerTime < 0.f && GetDistanceTo(Opponent) > PartnerRange)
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

    USceneComponent* Glove = Opponent->LeadGlove;
    if (PartnerTime < Windup)
    {
        Glove->SetRelativeLocation(FMath::Lerp(GuardPosition, LoadedGlove, PartnerTime / Windup));
        return;
    }

    if (Previous < FullReach)
    {
        Opponent->Extension = FMath::SmoothStep(Windup, FullReach, PartnerTime);
        const FVector Goal = FMath::Lerp(LoadedGlove, ExtendedGlove, Opponent->Extension);
        if (!bPartnerConnected && ExtendToTarget(Glove, Goal, Head->GetComponentLocation(), 19.))
        {
            bPartnerConnected = true;
            LinkRemaining = 0.f;
            bLinkedStraight = false;
            ShowContact(Red);
            ShowResult(EDrillCue::TookJab);
        }
        Opponent->ReachPosition = Glove->GetRelativeLocation();
        if (PartnerTime >= FullReach && !bPartnerConnected)
        {
            CounterRemaining = CounterWindow;
        }
    }
    if (PartnerTime >= FullReach)
    {
        Opponent->Extension = 1.f - FMath::SmoothStep(FullReach, ReturnToGuard, PartnerTime);
        Glove->SetRelativeLocation(FMath::Lerp(GuardPosition, Opponent->ReachPosition, Opponent->Extension));
    }
    if (PartnerTime >= ReturnToGuard)
    {
        PartnerTime -= PartnerPeriod;
        bPartnerConnected = false;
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
    const float PreviousTime = PunchTime;
    // Snap the jab back to guard faster when the other hand is ready to go.
    const float ReturnRate = CurrentPunch == EPunch::Jab && Queued == EPunch::Straight &&
        PreviousTime >= Motion.Peak ? 2.f : 1.f;
    PunchTime += DeltaSeconds * ReturnRate;
    if (PreviousTime < Motion.Peak)
    {
        Extension = FMath::SmoothStep(0.f, Motion.Peak, PunchTime);
        const FVector Goal = PunchPath(CurrentPunch, bBodyPunch, Extension);
        const FVector Target = bBodyPunch
            ? Opponent->UpperBody->GetComponentTransform().TransformPosition(FVector(5, 0, 17))
            : Opponent->Head->GetComponentLocation();
        if (!bPunchConnected && ExtendToTarget(Glove, Goal, Target, bBodyPunch ? 23. : 19.))
        {
            bPunchConnected = true;
            LastHit = CurrentPunch;
            bLastBody = bBodyPunch;
            Opponent->ShowContact(bCounterAttempt ? Mint : Gold, bBodyPunch);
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
        ReachPosition = Glove->GetRelativeLocation();
        if (PunchTime >= Motion.Peak && !bPunchConnected)
        {
            ShowResult(EDrillCue::Missed);
        }
    }

    if (PunchTime >= Motion.Peak)
    {
        Extension = 1.f - FMath::SmoothStep(Motion.Peak, Motion.Duration, PunchTime);
        Glove->SetRelativeLocation(FMath::Lerp(Motion.Guard, ReachPosition, Extension));
    }
    if (IsRearPunch(CurrentPunch))
    {
        LeadGlove->SetRelativeLocation(FMath::Lerp(GuardPosition, FVector(19, -14, 46), Extension));
    }
    if (PunchTime >= Motion.Duration)
    {
        PunchTime = -1.f;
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
    if (PartnerTime >= 0.f && PartnerTime < FullReach && !bPartnerConnected)
    {
        return EDrillCue::Slip;
    }
    if (CounterRemaining > 0.f)
    {
        return EDrillCue::CounterNow;
    }
    if (ResultTime > 0.f)
    {
        return LastResult;
    }
    return GetDistanceTo(Opponent) > PartnerRange ? EDrillCue::StepCloser : EDrillCue::None;
}

FString ABoxingFighter::GetContactLabel() const
{
    FString Label;
    switch (LastHit)
    {
    case EPunch::Jab: Label = TEXT("1  JAB"); break;
    case EPunch::Straight: Label = TEXT("2  STRAIGHT"); break;
    case EPunch::LeftHook: Label = TEXT("3  LEFT HOOK"); break;
    case EPunch::RightHook: Label = TEXT("4  RIGHT HOOK"); break;
    case EPunch::LeftUppercut: Label = TEXT("5  LEFT UPPERCUT"); break;
    case EPunch::RightUppercut: Label = TEXT("6  RIGHT UPPERCUT"); break;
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
    const auto* Fighter = Cast<ABoxingFighter>(GetOwningPawn());
    if (!Fighter || !Canvas)
    {
        return;
    }

    FString Label;
    FLinearColor Color = FLinearColor::White;
    switch (Fighter->GetDrillCue())
    {
    case EDrillCue::StepCloser:
        Label = TEXT("STEP CLOSER");
        break;
    case EDrillCue::Slip:
        Label = TEXT("SLIP");
        Color = Gold;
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
    const float Scale = FMath::Clamp(Canvas->SizeY / 720.f, 0.8f, 2.f);
    float Width, Height;
    GetTextSize(Label, Width, Height, Font, Scale);
    const float X = (Canvas->SizeX - Width) * 0.5f;
    const float Y = Canvas->SizeY * 0.07f;
    DrawRect(FLinearColor(0.01f, 0.015f, 0.025f, 0.86f), X - 14 * Scale, Y - 6 * Scale,
             Width + 28 * Scale, Height + 12 * Scale);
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
    UWorld* World = GetWorld();
#if PLATFORM_MAC
    // Apply after user settings load, and leave the editor and lower limits alone.
    if (World->WorldType == EWorldType::Game && (GEngine->GetMaxFPS() <= 0.f || GEngine->GetMaxFPS() > 30.f))
    {
        GEngine->SetMaxFPS(30.f);
    }
#endif
    const FLinearColor Canvas(0.17f, 0.29f, 0.38f);
    const FLinearColor Frame(0.065f, 0.08f, 0.11f);
    Box(World, FVector(0, 0, -70), FVector(2100, 1700, 20), Frame);
    Box(World, FVector(0, 0, -30), FVector(650, 650, 60), Canvas);
    Box(World, FVector(0, -690, 130), FVector(1900, 40, 380), Frame);
    Box(World, FVector(-840, 0, 130), FVector(40, 1380, 380), Frame);
    for (const float Side : {-1.f, 1.f})
    {
        for (const float End : {-1.f, 1.f})
        {
            Box(World, FVector(Side * 306, End * 306, 70), FVector(20, 20, 140), Side < 0 ? Blue : Red);
        }
        for (const float Height : {50.f, 83.f, 116.f})
        {
            Box(World, FVector(Side * 306, 0, Height), FVector(5, 612, 5), FLinearColor::White);
            Box(World, FVector(0, Side * 306, Height), FVector(612, 5, 5), FLinearColor::White);
        }
    }
    if (auto* Light = World->SpawnActor<ADirectionalLight>(FVector::ZeroVector, FRotator(-55, -40, 0)))
    {
        Light->GetLightComponent()->SetIntensity(4.f);
    }
    if (auto* Fill = World->SpawnActor<ADirectionalLight>(FVector::ZeroVector, FRotator(-30, 140, 0)))
    {
        Fill->GetLightComponent()->SetIntensity(1.5f);
        Fill->GetLightComponent()->SetCastShadows(false);
    }
}
