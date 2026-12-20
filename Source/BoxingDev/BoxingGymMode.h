#pragma once

#include "CoreMinimal.h"
#include "GameFramework/GameModeBase.h"
#include "GameFramework/HUD.h"
#include "GameFramework/Pawn.h"
#include "BoxingGymMode.generated.h"

class UCameraComponent;
class UMaterialInstanceDynamic;
class UStaticMeshComponent;

enum class EDrillCue : uint8
{
    None, StepCloser, Slip, CounterNow, TookJab, Landed, CounterLanded, Missed
};

UCLASS()
class ABoxingFighter : public APawn
{
    GENERATED_BODY()

public:
    ABoxingFighter();
    void SetOpponent(ABoxingFighter* Other);
    EDrillCue GetDrillCue() const;
    virtual void CalcCamera(float DeltaSeconds, FMinimalViewInfo& OutResult) override;

protected:
    virtual void PostInitializeComponents() override;
    virtual void Tick(float DeltaSeconds) override;
    virtual void SetupPlayerInputComponent(UInputComponent* Input) override;

private:
    friend class FBoxingSparringTest;

    void StartJab();
    void AdvanceDrill(float DeltaSeconds, FVector2D Step, FVector2D TargetLean);
    void MoveAndLean(float DeltaSeconds, FVector2D Step, FVector2D TargetLean);
    void AdvancePartner(float DeltaSeconds);
    void AdvancePlayerJab(float DeltaSeconds);
    void ShowContact(FLinearColor Color);
    void FadeContact(float DeltaSeconds);
    void ShowResult(EDrillCue Result);

    UPROPERTY()
    TObjectPtr<USceneComponent> UpperBody;

    UPROPERTY()
    TObjectPtr<UStaticMeshComponent> Head;

    UPROPERTY()
    TObjectPtr<UStaticMeshComponent> LeadGlove;

    UPROPERTY()
    TObjectPtr<UCameraComponent> RingsideCamera;

    UPROPERTY()
    TObjectPtr<ABoxingFighter> Opponent;

    UPROPERTY()
    TObjectPtr<UMaterialInstanceDynamic> BodyMaterial;

    FVector2D Lean = FVector2D::ZeroVector;
    float ContactTime = 0.f;
    float JabTime = -1.f;
    bool bJabConnected = false;
    bool bCounterAttempt = false;

    // Negative time is the guard interval before the next windup.
    float PartnerTime = -1.5f;
    bool bPartnerConnected = false;
    float CounterRemaining = 0.f;
    EDrillCue LastResult = EDrillCue::None;
    float ResultTime = 0.f;
};

UCLASS()
class ABoxingDrillHUD : public AHUD
{
    GENERATED_BODY()

public:
    virtual void DrawHUD() override;
};

UCLASS()
class ABoxingGymMode : public AGameModeBase
{
    GENERATED_BODY()

public:
    ABoxingGymMode();
    virtual void RestartPlayer(AController* NewPlayer) override;

protected:
    virtual void BeginPlay() override;

private:
    UPROPERTY()
    TObjectPtr<ABoxingFighter> PracticePartner;
};
