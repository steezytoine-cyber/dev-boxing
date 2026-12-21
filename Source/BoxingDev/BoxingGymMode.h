#pragma once

#include "CoreMinimal.h"
#include "GameFramework/GameModeBase.h"
#include "GameFramework/HUD.h"
#include "GameFramework/Pawn.h"
#include "BoxingGymMode.generated.h"

class UCameraComponent;
class UBoxerRig;

enum class EDrillCue : uint8
{
    None, StepCloser, Slip, CounterNow, TookJab, Landed, StraightLanded, OneTwo, CounterLanded, Missed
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
    void StartStraight();
    void BeginPunch(bool bRear);
    USceneComponent* ActiveGlove() const;
    void UpdatePose();
    void AdvanceDrill(float DeltaSeconds, FVector2D Step, FVector2D TargetLean);
    void MoveAndLean(float DeltaSeconds, FVector2D Step, FVector2D TargetLean);
    void AdvancePartner(float DeltaSeconds);
    void AdvancePlayerPunch(float DeltaSeconds);
    void ShowContact(FLinearColor Color);
    void FadeContact(float DeltaSeconds);
    void ShowResult(EDrillCue Result);

    UPROPERTY()
    TObjectPtr<USceneComponent> UpperBody;

    UPROPERTY()
    TObjectPtr<USceneComponent> Head;

    UPROPERTY()
    TObjectPtr<USceneComponent> LeadGlove;

    UPROPERTY()
    TObjectPtr<USceneComponent> RearGlove;

    UPROPERTY()
    TObjectPtr<UCameraComponent> RingsideCamera;

    UPROPERTY()
    TObjectPtr<ABoxingFighter> Opponent;

    UPROPERTY()
    TObjectPtr<UBoxerRig> Rig;

    FVector FootVelocity = FVector::ZeroVector;
    FVector ReachPosition = FVector::ZeroVector;
    float Extension = 0.f;

    FVector2D Lean = FVector2D::ZeroVector;
    float ContactTime = 0.f;
    float PunchTime = -1.f;
    bool bRearStraight = false;
    bool bStraightQueued = false;
    float LinkRemaining = 0.f;
    bool bLinkedStraight = false;
    bool bPunchConnected = false;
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
