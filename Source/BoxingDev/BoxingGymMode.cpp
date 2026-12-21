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
constexpr float JabDuration = 0.34f;
constexpr float JabExtensionTime = 0.12f;
constexpr float PartnerRange = 114.f;
constexpr float Windup = 0.48f;
constexpr float FullReach = Windup + 0.16f;
constexpr float ReturnToGuard = FullReach + 0.32f;
constexpr float PartnerPeriod = 2.5f;
constexpr float CounterWindow = 0.65f;
const FVector LoadedGlove(23, -14, 47);
const FVector ExtendedGlove(89, 0, 55);
const FVector GuardPosition(31, -14, 38);
const FLinearColor Blue(0.03f, 0.32f, 0.8f);
const FLinearColor Red(0.74f, 0.07f, 0.045f);
const FLinearColor Gold(1.f, 0.63f, 0.1f);
const FLinearColor Mint(0.1f, 1.f, 0.64f);

// Sweep the glove to first contact, then recover from there even at close range.
bool ExtendToHead(USceneComponent* Glove, const FVector& Destination, const FVector& Head)
{
    constexpr double Radius = 19.; // Head plus glove in centimetres.
    const FTransform& Parent = Glove->GetAttachParent()->GetComponentTransform();
    const FVector Start = Glove->GetRelativeLocation();
    const FVector Target = Parent.InverseTransformPosition(Head);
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
        Body.TransformPosition(LeadGlove->GetRelativeLocation()), Extension,
        FMath::Max(0.f, ContactTime / 0.18f));
}

void ABoxingFighter::SetOpponent(ABoxingFighter* Other)
{
    Opponent = Other;
    Other->SetActorTickEnabled(false);
    Other->LeadGlove->SetRelativeLocation(GuardPosition);
    Other->Rig->SetRedCorner();
    Other->UpdatePose();
}

void ABoxingFighter::ShowContact(FLinearColor Color)
{
    ContactTime = 0.18f;
    Rig->SetImpactColor(Color);
}

void ABoxingFighter::FadeContact(float DeltaSeconds)
{
    if (ContactTime > 0.f)
    {
        ContactTime -= DeltaSeconds;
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
    Input->BindAction(TEXT("Jab"), IE_Pressed, this, &ABoxingFighter::StartJab);
}

void ABoxingFighter::StartJab()
{
    if (JabTime < 0.f)
    {
        JabTime = 0.f;
        bJabConnected = false;
        bCounterAttempt = CounterRemaining > 0.f;
        CounterRemaining = 0.f;
    }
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
        FadeContact(Dt);
        Opponent->FadeContact(Dt);
        CounterRemaining = FMath::Max(0.f, CounterRemaining - Dt);
        ResultTime = FMath::Max(0.f, ResultTime - Dt);
        // Once the glove lands, body momentum must not drag it through the target.
        const FVector GloveBeforeStep = LeadGlove->GetComponentLocation();
        MoveAndLean(Dt, Step, TargetLean);
        if (bJabConnected && JabTime >= 0.f && JabTime < JabExtensionTime)
        {
            LeadGlove->SetWorldLocation(GloveBeforeStep);
        }
        AdvancePartner(Dt);
        AdvancePlayerJab(Dt);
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
    // Carry momentum into a jab, plant at extension and regain steering on recovery.
    const float Mobility = JabTime < 0.f ? 1.f :
        FMath::Lerp(.18f, 1.f, FMath::SmoothStep(JabExtensionTime, JabDuration, JabTime));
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
    if (JabTime < 0.f || JabTime >= JabExtensionTime)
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
    UpperBody->SetRelativeLocation(FVector(0, 0, 100) + LeanOffset * 18.f);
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
        if (!bPartnerConnected && ExtendToHead(Glove, Goal, Head->GetComponentLocation()))
        {
            bPartnerConnected = true;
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

void ABoxingFighter::AdvancePlayerJab(float DeltaSeconds)
{
    if (JabTime < 0.f)
    {
        return;
    }
    const float PreviousTime = JabTime;
    JabTime += DeltaSeconds;
    if (PreviousTime < JabExtensionTime)
    {
        Extension = FMath::SmoothStep(0.f, JabExtensionTime, JabTime);
        const FVector Goal = FMath::Lerp(GuardPosition, ExtendedGlove, Extension);
        if (!bJabConnected && ExtendToHead(LeadGlove, Goal, Opponent->Head->GetComponentLocation()))
        {
            bJabConnected = true;
            Opponent->ShowContact(bCounterAttempt ? Mint : Gold);
            ShowResult(bCounterAttempt ? EDrillCue::CounterLanded : EDrillCue::Landed);
        }
        ReachPosition = LeadGlove->GetRelativeLocation();
        if (JabTime >= JabExtensionTime && !bJabConnected)
        {
            ShowResult(EDrillCue::Missed);
        }
    }

    if (JabTime >= JabExtensionTime)
    {
        Extension = 1.f - FMath::SmoothStep(JabExtensionTime, JabDuration, JabTime);
        LeadGlove->SetRelativeLocation(FMath::Lerp(GuardPosition, ReachPosition, Extension));
    }
    if (JabTime >= JabDuration)
    {
        JabTime = -1.f;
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
        Label = TEXT("JAB LANDED");
        Color = Gold;
        break;
    case EDrillCue::CounterLanded:
        Label = TEXT("COUNTER LANDED");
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
