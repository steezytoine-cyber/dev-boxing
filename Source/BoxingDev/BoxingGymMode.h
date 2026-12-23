#pragma once

#include "CoreMinimal.h"
#include "BoxingCombat.h"
#include "GameFramework/GameModeBase.h"
#include "GameFramework/HUD.h"
#include "GameFramework/Pawn.h"
#include "BoxingGymMode.generated.h"

class UCameraComponent;
class UBoxerRig;

enum class EDrillCue : uint8
{
    None, Feint, Parried, Partial, StepCloser, Slip, OneTwoIncoming, StraightIncoming, BodyIncoming, BlockedHigh,
    BlockedLow, TookStraight, TookBody, CounterNow, TookJab, Landed, StraightLanded, HookLanded, UppercutLanded, OneTwo, CounterLanded, Missed
};

UCLASS()
class ABoxingFighter : public APawn
{
    GENERATED_BODY()

public:
    ABoxingFighter();
    void SetOpponent(ABoxingFighter* Other);
    EDrillCue GetDrillCue() const;
    FString GetContactLabel() const;
    FString GetStanceLabel() const;
    bool IsMovementDrill() const { return bMovementDrill; }
    bool IsPartnerMoving() const { return bMobilePartner; }
    virtual void CalcCamera(float DeltaSeconds, FMinimalViewInfo& OutResult) override;

protected:
    virtual void PostInitializeComponents() override;
    virtual void Tick(float DeltaSeconds) override;
    virtual void SetupPlayerInputComponent(UInputComponent* Input) override;

private:
    friend class FBoxingSparringTest;
    friend class FBoxingCombatTest;
    friend class ABoxingDrillHUD;
    BoxingCombat::FCondition Condition;
    bool bFeint = false;
    bool bReturningFeint = false;
    float GuardAge = 1.f;
    float RollTime = 0.f;
    float RollLock = 0.f;
    float LastPower = 0.f;
    float ImpactHold = 0.f;
    bool bGlancing = false;
    float Deliver(ABoxingFighter& Receiver, const FVector& Sweep, float Dt, float Quality,
        bool bBody, bool bCounter);

    UPROPERTY(Transient)
    TObjectPtr<class UInputMappingContext> FightControls;

    UPROPERTY(Transient)
    TArray<TObjectPtr<class UInputAction>> StickActions;

    virtual void EndPlay(const EEndPlayReason::Type Reason) override;
    void SetBlocking(bool bHeld);
    void AdvanceGuard(float Dt);
    bool CatchOnGuard(USceneComponent* Glove, const FVector& Goal, bool bBody, bool bCanCounter, float Dt);
    void RecordFrame();
    void SwitchStance();
    void BlendGuard();
    void SetBodyHeld(bool bHeld);
    void PunchButton(EBoxingPunch Key, bool bPressed);
    void FlushPending();
    void RequestPunch(EBoxingPunch Punch, bool bBody);
    void BeginPunch(EBoxingPunch Punch, bool bBody);
    USceneComponent* ActiveGlove() const;
    void UpdatePose();
    void AdvanceDrill(float DeltaSeconds, FVector2D Step, FVector2D TargetLean);
    void MoveAndLean(float DeltaSeconds, FVector2D Step, FVector2D TargetLean);
    void TogglePartnerFootwork();
    void MovePartner(float Dt);
    void AdvancePartner(float DeltaSeconds);
    void AdvancePlayerPunch(float DeltaSeconds);
    void ShowContact(FLinearColor Color, EBoxingPunch Punch, bool bBody, bool bSouthpaw, float Quality);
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
    FVector ReturningHand = FVector::ZeroVector;
    float TurnCarry = 0.f;
    float CarryDip = 0.f;
    float Extension = 0.f;

    FVector2D Lean = FVector2D::ZeroVector;
    float ContactTime = 0.f;
    FVector ReactionStart = FVector::ZeroVector;
    FVector ReactionPeak = FVector::ZeroVector;
    FVector ContactNormal = FVector::ZeroVector;
    float PunchTime = -1.f;
    EBoxingPunch CurrentPunch = EBoxingPunch::Jab;
    EBoxingPunch Pending = EBoxingPunch::None;
    EBoxingPunch Queued = EBoxingPunch::None;
    EBoxingPunch LastHit = EBoxingPunch::None;
    float ChordRemaining = 0.f;
    bool bSwitchRequested = false;
    bool bLastSouthpaw = false;
    bool bBodyHeld = false;
    bool bPendingBody = false;
    bool bQueuedBody = false;
    bool bBodyPunch = false;
    bool bBodyImpact = false;
    bool bLastBody = false;
    float LinkRemaining = 0.f;
    bool bLinkedStraight = false;
    bool bPunchConnected = false;
    bool bCounterAttempt = false;

    // Negative time is the guard interval before the next windup.
    float PartnerTime = -1.5f;
    bool bMobilePartner = true;
    float CircleSide = 1.f;
    float BackStep = 0.f;
    enum class EExchange : uint8 { Jab, OneTwo, Body };
    EExchange Exchange = EExchange::Jab;
    bool bSecondShot = false;
    bool bBlocking = false;
    float HighGuard = 0.f;
    float LowGuard = 0.f;
    float GuardKick = 0.f;
    bool bPunchFromGuard = false;
    FVector RaisedLead = FVector::ZeroVector;
    FVector RaisedRear = FVector::ZeroVector;
    int32 PortraitFrame = INDEX_NONE;
    bool bMovementDrill = false;
    bool bMeasureFrames = false;
    int32 FocusSamples = 0;
    double GameMs = 0., DrawMs = 0., GpuMs = 0., PoseMs = 0.;
    int32 GpuSamples = 0;
    double LastPoseMs = 0.;
    double LastFrame = 0.;
    double WarmupEnd = 0.;
    TArray<double> FrameSamples;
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
    void BuildGym();

    UPROPERTY()
    TObjectPtr<ABoxingFighter> PracticePartner;
};
