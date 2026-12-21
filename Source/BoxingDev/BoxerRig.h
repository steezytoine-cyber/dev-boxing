#pragma once

#include "CoreMinimal.h"
#include "BoxingPunch.h"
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
    void SetImpactColor(FLinearColor Color);
    void Step(float DeltaSeconds, const FVector& WorldVelocity);
    void Pose(const FTransform& Body, const FVector& Head, const FVector& LeadHand,
              const FVector& RearHand, EBoxingPunch Punch, float Extension,
              float Dip, float Impact, bool bBodyImpact);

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

    FVector StancePoint(int32 Side) const;
    FVector Feet[2];
    FVector LiftOff;
    FVector Landing;
    int32 MovingFoot = INDEX_NONE;
    float StepPhase = 0.f;
    float Lift = 0.f;
    float Breath = 0.f;
};
