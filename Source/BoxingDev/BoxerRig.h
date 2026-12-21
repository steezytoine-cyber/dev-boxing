#pragma once

#include "CoreMinimal.h"
#include "BoxingPunch.h"
#include "BoxerSkeleton.h"
#include "Components/SceneComponent.h"
#include "BoxerRig.generated.h"

class UMaterialInstanceDynamic;
class UProceduralMeshComponent;

// A shared articulated training model. Feet stay in world space during support.
// The head and fist targets are also the gameplay contact points.
UCLASS()
class UBoxerRig : public USceneComponent
{
    GENERATED_BODY()

public:
    void Build();
    void SetRedCorner();
    void SwapFeet();
    bool IsSouthpaw() const { return bSouthpaw; }
    bool ChangingStance() const { return SwitchTime < SwitchDuration; }
    bool FeetReady() const { return MovingFoot == INDEX_NONE && !ChangingStance(); }
    float SwitchBlend() const { return FMath::SmoothStep(0.f, SwitchDuration, SwitchTime); }
    FVector InStance(FVector Point) const;
    void SetImpactColor(FLinearColor Color);
    void Step(float DeltaSeconds, const FVector& WorldVelocity);
    void Pose(const FTransform& Body, const FVector& Head, const FVector& LeadHand,
              const FVector& RearHand, EBoxingPunch Punch, float Extension,
              float Dip, float Windup, const FVector& Reaction, bool bBodyImpact);

private:
    friend class FBoxingSparringTest;

    UPROPERTY()
    TArray<TObjectPtr<UProceduralMeshComponent>> Parts;

    UPROPERTY()
    TObjectPtr<UMaterialInstanceDynamic> Skin;

    UPROPERTY()
    TObjectPtr<UMaterialInstanceDynamic> Kit;

    UPROPERTY()
    TObjectPtr<UMaterialInstanceDynamic> Belt;

    FBoxerSkeleton Bones;
    void BuildProfile(bool bBeard);
    bool bRedCorner = false;
    FVector StancePoint(int32 Side) const;
    static constexpr float SwitchDuration = .32f;
    float SwitchTime = SwitchDuration;
    bool bSouthpaw = false;
    FVector Feet[2];
    FVector LiftOff;
    FVector Landing;
    int32 MovingFoot = INDEX_NONE;
    float StepPhase = 0.f;
    float Lift = 0.f;
    float Breath = 0.f;
};
