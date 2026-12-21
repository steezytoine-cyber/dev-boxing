#pragma once

#include "CoreMinimal.h"

class UProceduralMeshComponent;
struct FBoxerSkeleton;

// One section for the connected upper body, eyes and the legs beneath the shorts.
// Positions and normals are in the fighter's local space.
struct FBoxerSurface
{
    bool Load(UProceduralMeshComponent* Mesh, bool bRed);
    void Deform(UProceduralMeshComponent* Mesh, const FBoxerSkeleton& Bones, bool bRed);

private:
    struct FPoint
    {
        FVector Bind;
        double Head, Arm, Forearm;
    };
    FVector HeadCenter, Shoulder, Elbow, Wrist;
    int32 UpperCount = 0;
    TArray<FPoint> Points;
    TArray<int32> Indices;
    TArray<FVector> Positions, Normals;
    TArray<FColor> Colors, Shaded;
    void RebuildNormals();
};
