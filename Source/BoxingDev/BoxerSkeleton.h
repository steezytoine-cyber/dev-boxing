#pragma once

#include "CoreMinimal.h"
#include "ReferenceSkeleton.h"

// Runtime reference skeleton in the boxer's own space. Capture the first
// neutral guard as the bind pose. Keep physical left/right names across a swap.
struct FBoxerSkeleton
{
    enum EBone : int32
    {
        Root, Pelvis, Spine, Chest, Neck, Head,
        ClavicleL, UpperArmL, LowerArmL, HandL, GloveL, ThighL, CalfL, FootL, BallL,
        ClavicleR, UpperArmR, LowerArmR, HandR, GloveR, ThighR, CalfR, FootR, BallR,
        Count
    };
    static constexpr int32 SideStride = ClavicleR - ClavicleL;
    FReferenceSkeleton Reference;
    FTransform Pose[Count];
    FTransform Local[Count];

    void Set(int32 Bone, const FTransform& Transform)
    {
        Pose[Bone] = Transform;
        const int32 Parent = Parents[Bone];
        Local[Bone] = Parent == INDEX_NONE ? Transform : Transform.GetRelativeTransform(Pose[Parent]);
    }

    void Attach(int32 Bone, const FTransform& Transform)
    {
        Local[Bone] = Transform;
        Pose[Bone] = Transform * Pose[Parents[Bone]];
    }

    void Bind()
    {
        if (Reference.GetRawBoneNum() > 0)
        {
            return;
        }
        static const TCHAR* Names[Count] = {
            TEXT("root"), TEXT("pelvis"), TEXT("spine_01"), TEXT("spine_02"), TEXT("neck_01"), TEXT("head"),
            TEXT("clavicle_l"), TEXT("upperarm_l"), TEXT("lowerarm_l"), TEXT("hand_l"), TEXT("glove_l"),
            TEXT("thigh_l"), TEXT("calf_l"), TEXT("foot_l"), TEXT("ball_l"),
            TEXT("clavicle_r"), TEXT("upperarm_r"), TEXT("lowerarm_r"), TEXT("hand_r"), TEXT("glove_r"),
            TEXT("thigh_r"), TEXT("calf_r"), TEXT("foot_r"), TEXT("ball_r")
        };
        FReferenceSkeletonModifier Edit(Reference, nullptr);
        for (int32 I = 0; I < Count; ++I)
        {
            Edit.Add(FMeshBoneInfo(FName(Names[I]), FString(Names[I]), Parents[I]), Local[I]);
        }
    }

private:
    static constexpr int32 Parents[Count] = {
        INDEX_NONE, Root, Pelvis, Spine, Chest, Neck,
        Chest, ClavicleL, UpperArmL, LowerArmL, HandL, Pelvis, ThighL, CalfL, FootL,
        Chest, ClavicleR, UpperArmR, LowerArmR, HandR, Pelvis, ThighR, CalfR, FootR
    };
};
