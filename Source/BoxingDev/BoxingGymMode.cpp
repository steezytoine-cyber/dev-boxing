#include "BoxingGymMode.h"

#include "Camera/CameraComponent.h"
#include "Components/DirectionalLightComponent.h"
#include "Components/InputComponent.h"
#include "Components/StaticMeshComponent.h"
#include "Engine/DirectionalLight.h"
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
const FVector GuardPosition(22, -20, 16);
const FLinearColor Blue(0.03f, 0.32f, 0.8f);
const FLinearColor Red(0.74f, 0.07f, 0.045f);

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
    AddPiece(TEXT("Head"), UpperBody, FVector(5, 0, 46), FVector(30, 30, 37));
    AddPiece(TEXT("LeftLeg"), RootComponent, FVector(12, -15, 41), FVector(23, 24, 80));
    AddPiece(TEXT("RightLeg"), RootComponent, FVector(-12, 15, 41), FVector(23, 24, 80));
    LeadGlove = AddPiece(TEXT("LeadGlove"), UpperBody, GuardPosition, FVector(25, 24, 24));
    AddPiece(TEXT("RearGlove"), UpperBody, FVector(14, 22, 22), FVector(24, 24, 24));

    RingsideCamera = CreateDefaultSubobject<UCameraComponent>(TEXT("RingsideCamera"));
    RingsideCamera->SetupAttachment(RootComponent);
    RingsideCamera->SetFieldOfView(72.f);
}

void ABoxingFighter::BeginPlay()
{
    Super::BeginPlay();
    TArray<UStaticMeshComponent*> Parts;
    GetComponents(Parts);
    for (auto* Part : Parts)
    {
        const bool bGlove = Part->GetName().EndsWith(TEXT("Glove"));
        auto* Material = SetColor(Part, bGlove ? Blue : FLinearColor(0.28f, 0.41f, 0.52f));
        if (Part->GetFName() == FName(TEXT("Torso")))
        {
            BodyMaterial = Material;
        }
    }
}

void ABoxingFighter::SetOpponent(ABoxingFighter* Other)
{
    Opponent = Other;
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

void ABoxingFighter::ShowContact()
{
    ContactTime = 0.18f;
    if (BodyMaterial)
    {
        BodyMaterial->SetVectorParameterValue(TEXT("Color"), FLinearColor(1.f, 0.63f, 0.1f));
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
    }
}

void ABoxingFighter::Tick(float DeltaSeconds)
{
    Super::Tick(DeltaSeconds);
    if (ContactTime > 0.f)
    {
        ContactTime -= DeltaSeconds;
        if (ContactTime <= 0.f && BodyMaterial)
        {
            BodyMaterial->SetVectorParameterValue(TEXT("Color"), FLinearColor(0.28f, 0.41f, 0.52f));
        }
    }
    if (!Controller || !InputComponent || !IsValid(Opponent))
    {
        return;
    }

    const FVector2D Step = Stick(InputComponent->GetAxisValue(TEXT("StepHorizontal")),
        InputComponent->GetAxisValue(TEXT("StepVertical")), 0.18f);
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
    Opponent->SetActorRotation(FRotator(0, (-Facing).Rotation().Yaw, 0));

    const FVector2D TargetLean = Stick(InputComponent->GetAxisValue(TEXT("LeanHorizontal")),
        InputComponent->GetAxisValue(TEXT("LeanVertical")), 0.22f);
    Lean = FMath::Vector2DInterpTo(Lean, TargetLean, DeltaSeconds, 13.f);
    const FVector LeanOffset = GetActorRotation().UnrotateVector(FVector(Lean.X, -Lean.Y, 0));
    UpperBody->SetRelativeLocation(FVector(0, 0, 100) + LeanOffset * 13.f);
    UpperBody->SetRelativeRotation(FRotator(-LeanOffset.X * 17.f, 0, LeanOffset.Y * 17.f));

    if (JabTime < 0.f)
    {
        return;
    }
    const float PreviousTime = JabTime;
    JabTime += DeltaSeconds;
    if (PreviousTime < JabExtensionTime)
    {
        const FVector Start = UpperBody->GetComponentTransform().TransformPosition(GuardPosition);
        const float Progress = FMath::Clamp(JabTime / JabExtensionTime, 0.f, 1.f);
        const FVector End = UpperBody->GetComponentTransform().TransformPosition(
            GuardPosition + FVector(67, 13, 0) * Progress);
        const FVector Center = Opponent->GetActorLocation() + FVector(0, 0, 116);
        if (!bJabConnected && FVector::DistSquared(
            Center, FMath::ClosestPointOnSegment(Center, Start, End)) <= FMath::Square(30.f))
        {
            bJabConnected = true;
            Opponent->ShowContact();
        }
    }
    const float Extension = JabTime <= JabExtensionTime ? JabTime / JabExtensionTime
        : FMath::Clamp((JabDuration - JabTime) / (JabDuration - JabExtensionTime), 0.f, 1.f);
    LeadGlove->SetRelativeLocation(GuardPosition + FVector(67, 13, 0) * Extension);
    if (JabTime >= JabDuration)
    {
        JabTime = -1.f;
    }
}

ABoxingGymMode::ABoxingGymMode()
{
    DefaultPawnClass = ABoxingFighter::StaticClass();
}

void ABoxingGymMode::RestartPlayer(AController* NewPlayer)
{
    if (!IsValid(NewPlayer))
    {
        return;
    }
    if (!IsValid(PracticePartner))
    {
        PracticePartner = GetWorld()->SpawnActor<ABoxingFighter>(FVector(120, 0, 0), FRotator(0, 180, 0));
    }
    RestartPlayerAtTransform(NewPlayer, FTransform(FRotator::ZeroRotator, FVector(-120, 0, 0)));
    if (auto* Fighter = Cast<ABoxingFighter>(NewPlayer->GetPawn()); Fighter && PracticePartner)
    {
        Fighter->SetOpponent(PracticePartner);
    }
}

void ABoxingGymMode::BeginPlay()
{
    Super::BeginPlay();
    UWorld* World = GetWorld();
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
