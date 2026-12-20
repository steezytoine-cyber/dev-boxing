#include "BoxingGymMode.h"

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
constexpr float FighterSpacing = 58.f;
constexpr float JabDuration = 0.34f;
constexpr float JabExtensionTime = 0.12f;
constexpr float PartnerRange = 114.f;
constexpr float Windup = 0.48f;
constexpr float FullReach = Windup + 0.16f;
constexpr float ReturnToGuard = FullReach + 0.32f;
constexpr float PartnerPeriod = 2.5f;
constexpr float CounterWindow = 0.65f;
const FVector LoadedGlove(14, -12, 34);
const FVector ExtendedGlove(89, 0, 46);
const FVector GuardPosition(22, -20, 16);
const FLinearColor Blue(0.03f, 0.32f, 0.8f);
const FLinearColor Red(0.74f, 0.07f, 0.045f);
const FLinearColor BodyColor(0.28f, 0.41f, 0.52f);
const FLinearColor Gold(1.f, 0.63f, 0.1f);
const FLinearColor Mint(0.1f, 1.f, 0.64f);

bool GloveTouches(const FVector& Start, const FVector& End, const FVector& Target, float Radius)
{
    return FVector::DistSquared(Target, FMath::ClosestPointOnSegment(Target, Start, End))
        <= FMath::Square(Radius);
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

    auto AddPiece = [this](const TCHAR* Name, USceneComponent* Parent, FVector Position, FVector Size)
    {
        auto* Mesh = CreateDefaultSubobject<UStaticMeshComponent>(FName(Name));
        Mesh->SetupAttachment(Parent);
        Mesh->SetRelativeLocation(Position);
        SetShape(Mesh, TEXT("/Engine/BasicShapes/Sphere.Sphere"), Size);
        return Mesh;
    };

    AddPiece(TEXT("Torso"), UpperBody, FVector::ZeroVector, FVector(44, 55, 68));
    Head = AddPiece(TEXT("Head"), UpperBody, FVector(5, 0, 46), FVector(30, 30, 37));
    AddPiece(TEXT("LeftLeg"), RootComponent, FVector(12, -15, 41), FVector(23, 24, 80));
    AddPiece(TEXT("RightLeg"), RootComponent, FVector(-12, 15, 41), FVector(23, 24, 80));
    LeadGlove = AddPiece(TEXT("LeadGlove"), UpperBody, GuardPosition, FVector(25, 24, 24));
    AddPiece(TEXT("RearGlove"), UpperBody, FVector(14, 22, 22), FVector(24, 24, 24));

    RingsideCamera = CreateDefaultSubobject<UCameraComponent>(TEXT("RingsideCamera"));
    RingsideCamera->SetupAttachment(RootComponent);
    RingsideCamera->SetFieldOfView(72.f);
}

void ABoxingFighter::PostInitializeComponents()
{
    Super::PostInitializeComponents();
    if (!GetWorld()->IsGameWorld())
    {
        return;
    }
    TArray<UStaticMeshComponent*> Parts;
    GetComponents(Parts);
    for (auto* Part : Parts)
    {
        const bool bGlove = Part->GetName().EndsWith(TEXT("Glove"));
        auto* Material = SetColor(Part, bGlove ? Blue : BodyColor);
        if (Part->GetFName() == FName(TEXT("Torso")))
        {
            BodyMaterial = Material;
        }
    }
}

void ABoxingFighter::SetOpponent(ABoxingFighter* Other)
{
    Opponent = Other;
    Other->SetActorTickEnabled(false);
    Other->LeadGlove->SetRelativeLocation(GuardPosition);
    TArray<UStaticMeshComponent*> Parts;
    Other->GetComponents(Parts);
    for (auto* Part : Parts)
    {
        if (Part->GetName().EndsWith(TEXT("Glove")))
        {
            SetColor(Part, Red);
        }
    }
}

void ABoxingFighter::ShowContact(FLinearColor Color)
{
    ContactTime = 0.18f;
    if (BodyMaterial)
    {
        BodyMaterial->SetVectorParameterValue(TEXT("Color"), Color);
    }
}

void ABoxingFighter::FadeContact(float DeltaSeconds)
{
    if (ContactTime > 0.f)
    {
        ContactTime -= DeltaSeconds;
        if (ContactTime <= 0.f && BodyMaterial)
        {
            BodyMaterial->SetVectorParameterValue(TEXT("Color"), BodyColor);
        }
    }
}

void ABoxingFighter::CalcCamera(float DeltaSeconds, FMinimalViewInfo& OutResult)
{
    RingsideCamera->GetCameraView(DeltaSeconds, OutResult);
    OutResult.Location = FVector(0, 690, 360);
    OutResult.Rotation = (FVector(0, 0, 56) - OutResult.Location).Rotation();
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
    while (Remaining > 0.f)
    {
        const float Dt = FMath::Min(Remaining, 1.f / 60.f);
        Remaining -= Dt;
        FadeContact(Dt);
        Opponent->FadeContact(Dt);
        CounterRemaining = FMath::Max(0.f, CounterRemaining - Dt);
        ResultTime = FMath::Max(0.f, ResultTime - Dt);
        MoveAndLean(Dt, Step, TargetLean);
        AdvancePartner(Dt);
        AdvancePlayerJab(Dt);
    }
}

void ABoxingFighter::MoveAndLean(float DeltaSeconds, FVector2D Step, FVector2D TargetLean)
{
    FVector Position = GetActorLocation() + FVector(Step.X, -Step.Y, 0) * 160.f * DeltaSeconds;
    Position.X = FMath::Clamp(Position.X, -FighterLimit, FighterLimit);
    Position.Y = FMath::Clamp(Position.Y, -FighterLimit, FighterLimit);
    const FVector ToPartner = Opponent->GetActorLocation() - Position;
    if (ToPartner.SizeSquared2D() >= FMath::Square(FighterSpacing))
    {
        SetActorLocation(Position);
    }
    const FVector Facing = Opponent->GetActorLocation() - GetActorLocation();
    SetActorRotation(FRotator(0, Facing.Rotation().Yaw, 0));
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

    UStaticMeshComponent* Glove = Opponent->LeadGlove;
    if (PartnerTime < Windup)
    {
        Glove->SetRelativeLocation(FMath::Lerp(GuardPosition, LoadedGlove, PartnerTime / Windup));
        return;
    }

    if (Previous < FullReach)
    {
        const FVector Start = Glove->GetComponentLocation();
        const float Alpha = FMath::Min(1.f, (PartnerTime - Windup) / (FullReach - Windup));
        Glove->SetRelativeLocation(FMath::Lerp(LoadedGlove, ExtendedGlove, Alpha));
        if (!bPartnerConnected && GloveTouches(Start, Glove->GetComponentLocation(),
                                              Head->GetComponentLocation(), 27.f))
        {
            bPartnerConnected = true;
            ShowContact(Red);
            ShowResult(EDrillCue::TookJab);
        }
        if (PartnerTime >= FullReach && !bPartnerConnected)
        {
            CounterRemaining = CounterWindow;
        }
    }
    if (PartnerTime >= FullReach)
    {
        const float Alpha = FMath::Min(1.f, (PartnerTime - FullReach) / (ReturnToGuard - FullReach));
        Glove->SetRelativeLocation(FMath::Lerp(ExtendedGlove, GuardPosition, Alpha));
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
    const FVector Travel(67, 13, 0);
    if (PreviousTime < JabExtensionTime)
    {
        const FVector Start = LeadGlove->GetComponentLocation();
        const float Progress = FMath::Min(JabTime / JabExtensionTime, 1.f);
        LeadGlove->SetRelativeLocation(GuardPosition + Travel * Progress);
        const FVector Target = Opponent->UpperBody->GetComponentLocation() + FVector(0, 0, 16);
        if (!bJabConnected && GloveTouches(Start, LeadGlove->GetComponentLocation(), Target, 30.f))
        {
            bJabConnected = true;
            Opponent->ShowContact(bCounterAttempt ? Mint : Gold);
            ShowResult(bCounterAttempt ? EDrillCue::CounterLanded : EDrillCue::Landed);
        }
        if (JabTime >= JabExtensionTime && !bJabConnected)
        {
            ShowResult(EDrillCue::Missed);
        }
    }

    if (JabTime >= JabExtensionTime)
    {
        const float Extension = FMath::Max(0.f, (JabDuration - JabTime) / (JabDuration - JabExtensionTime));
        LeadGlove->SetRelativeLocation(GuardPosition + Travel * Extension);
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
