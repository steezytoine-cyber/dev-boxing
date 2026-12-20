#pragma once

#include "CoreMinimal.h"
#include "GameFramework/GameModeBase.h"
#include "GameFramework/Pawn.h"
#include "BoxingGymMode.generated.h"

class UCameraComponent;
class UMaterialInstanceDynamic;
class UStaticMeshComponent;

UCLASS()
class ABoxingFighter : public APawn
{
    GENERATED_BODY()

public:
    ABoxingFighter();
    void SetOpponent(ABoxingFighter* Other);
    void ShowContact();
    virtual void CalcCamera(float DeltaSeconds, FMinimalViewInfo& OutResult) override;

protected:
    virtual void BeginPlay() override;
    virtual void Tick(float DeltaSeconds) override;
    virtual void SetupPlayerInputComponent(UInputComponent* Input) override;

private:
    void StartJab();

    UPROPERTY()
    TObjectPtr<USceneComponent> UpperBody;

    UPROPERTY()
    TObjectPtr<UStaticMeshComponent> LeadGlove;

    UPROPERTY()
    TObjectPtr<UCameraComponent> RingsideCamera;

    UPROPERTY()
    TObjectPtr<ABoxingFighter> Opponent;

    UPROPERTY()
    TObjectPtr<UMaterialInstanceDynamic> BodyMaterial;

    bool bJabConnected = false;
    float ContactTime = 0.f;
    FVector2D Lean = FVector2D::ZeroVector;
    float JabTime = -1.f;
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
