#include "BoxerSurface.h"
#include "BoxerSkeleton.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"
#include "ProceduralMeshComponent.h"
#include "Materials/MaterialInterface.h"

bool FBoxerSurface::Load(UProceduralMeshComponent* Mesh, bool bRed)
{
    const FString Path = FPaths::ProjectContentDir() / TEXT("Boxers") /
        (bRed ? TEXT("red.boxer") : TEXT("blue.boxer"));
    FString Data;
    if (!FFileHelper::LoadFileToString(Data, *Path)) return false;
    const bool bHasFinish = Data.StartsWith(TEXT("BXR3 "));
    const bool bTextured = Data.StartsWith(TEXT("BXR4 "));
    if (!bTextured && !bHasFinish && !Data.StartsWith(TEXT("BXR2 ")))
    {
        return false;
    }
    const TCHAR* Cursor = *Data + 5;
    bool bValid = true;
    auto Number = [&]()
    {
        while (FChar::IsWhitespace(*Cursor)) ++Cursor;
        const bool bNegative = *Cursor == '-';
        if (bNegative) ++Cursor;
        if (!FChar::IsDigit(*Cursor)) bValid = false;
        double Value = 0.;
        while (FChar::IsDigit(*Cursor)) Value = Value*10. + (*Cursor++ - '0');
        if (*Cursor == '.')
        {
            ++Cursor;
            double Place = .1;
            while (FChar::IsDigit(*Cursor))
            {
                Value += (*Cursor++ - '0') * Place;
                Place *= .1;
            }
        }
        if (Value > 100000.) { bValid = false; return 0.; }
        if (bNegative) Value = -Value;
        return Value;
    };
    auto Vector = [&]()
    {
        const double X = Number();
        const double Y = Number();
        return FVector(X, Y, Number());
    };
    const int32 Count = int32(Number());
    const int32 Triangles = int32(Number());
    UpperCount = int32(Number());
    if (!bValid || UpperCount < 3 || UpperCount >= Count || Triangles < 1) return false;
    HeadCenter = Vector();
    Shoulder = Vector();
    Elbow = Vector();
    Wrist = Vector();
    Points.Reserve(Count);
    for (int32 I = 0; I < Count; ++I)
    {
        FPoint& P = Points.AddDefaulted_GetRef();
        P.Bind = Vector();
        P.Head = Number();
        P.Arm = Number();
        P.Forearm = Number();
        const FVector RGB = Vector();
        // BXR4 alpha blends the skin maps with hair, eyes and compression gear.
        const double Finish = (bTextured || (bHasFinish && I < UpperCount)) ? Number() : 255.;
        if (bTextured)
        {
            const double U = Number();
            const double V = Number();
            UVs.Emplace(U, V);
        }
        if (!bValid || RGB.GetMin() < 0 || RGB.GetMax() > 255 || Finish < 0. || Finish > 255. ||
            !FMath::IsWithinInclusive(P.Head,0.,1.) || !FMath::IsWithinInclusive(P.Arm,0.,1.) ||
            !FMath::IsWithinInclusive(P.Forearm,0.,1.)) return false;
        Colors.Emplace(uint8(RGB.X), uint8(RGB.Y), uint8(RGB.Z), uint8(Finish));
        Positions.Add(P.Bind);
    }
    Indices.Reserve(Triangles*3);
    for (int32 I = 0; I < Triangles*3; ++I)
    {
        const int32 Index = int32(Number());
        if (!bValid || !Points.IsValidIndex(Index)) return false;
        Indices.Add(Index);
    }
    if (bTextured)
    {
        const int32 SeamCount = int32(Number());
        if (!bValid || SeamCount < 0 || SeamCount > Count) return false;
        for (int32 I = 0; I < SeamCount; ++I)
        {
            const int32 First = int32(Number());
            const int32 Duplicate = int32(Number());
            if (!bValid || First < 0 || First >= Duplicate || Duplicate >= Count ||
                Positions[First] != Positions[Duplicate]) return false;
            Seams.Emplace(First, Duplicate);
        }
        Tangents.SetNum(Count);
        for (FProcMeshTangent& T : Tangents) T.TangentX = FVector::ZeroVector;
    }
    auto* Material = LoadObject<UMaterialInterface>(nullptr, bTextured ?
        TEXT("/Game/FighterArt/M_CornerBlue.M_CornerBlue") :
        TEXT("/Engine/EngineDebugMaterials/VertexColorMaterial.VertexColorMaterial"));
    if (!Material) return false;
    Shaded.SetNumUninitialized(Colors.Num());
    HeadNormals.SetNumZeroed(UpperCount);
    for (int32 I = 0; I < Indices.Num(); I += 3)
    {
        const int32 A = Indices[I], B = Indices[I+1], C = Indices[I+2];
        if (A < UpperCount && B < UpperCount && C < UpperCount &&
            Points[A].Head == 1. && Points[B].Head == 1. && Points[C].Head == 1.)
        {
            const FVector N = FVector::CrossProduct(Positions[C]-Positions[A], Positions[B]-Positions[A]);
            HeadNormals[A] += N;
            HeadNormals[B] += N;
            HeadNormals[C] += N;
            if (bTextured) AccumulateTangent(A,B,C);
        }
        else
        {
            FlexibleIndices.Append(Indices.GetData()+I, 3);
        }
    }
    // Soften small facets on the portrait mesh once at load. Only average
    // adjacent rigid faces, preserving the sharp creases at lips and lids.
    TArray<FVector> Sums;
    for (int32 Pass = 0; Pass < 3; ++Pass)
    {
        Sums.Reset(UpperCount);
        Sums.AddZeroed(UpperCount);
        for (int32 I = 0; I < Indices.Num(); I += 3)
        {
            const int32 A = Indices[I], B = Indices[I+1], C = Indices[I+2];
            if (A >= UpperCount || B >= UpperCount || C >= UpperCount ||
                Points[A].Head != 1. || Points[B].Head != 1. || Points[C].Head != 1.) continue;
            const FVector Mean = (HeadNormals[A]+HeadNormals[B]+HeadNormals[C]).GetSafeNormal();
            Sums[A] += Mean;
            Sums[B] += Mean;
            Sums[C] += Mean;
        }
        for (int32 I = 0; I < UpperCount; ++I)
        {
            const FVector N = HeadNormals[I].GetSafeNormal();
            const FVector Avg = Sums[I].GetSafeNormal();
            if (FVector::DotProduct(N, Avg) > .55)
            {
                HeadNormals[I] = (N + Avg*2.).GetSafeNormal()*HeadNormals[I].Size();
            }
        }
    }
    if (bTextured)
    {
        HeadTangents.Reserve(UpperCount);
        for (int32 I = 0; I < UpperCount; ++I) HeadTangents.Add(Tangents[I].TangentX);
    }
    RebuildNormals(FQuat::Identity);
    Mesh->ClearAllMeshSections();
    Mesh->CreateMeshSection(0, Positions, Indices, Normals, UVs, Colors, Tangents, false);
    Mesh->SetMaterial(0,Material);
    UE_LOG(LogTemp, Display, TEXT("Loaded boxer surface %s (%d vertices, %d triangles)"), *Path, Count, Triangles);
    return true;
}

void FBoxerSurface::AccumulateTangent(int32 A, int32 B, int32 C)
{
    const FVector2D U = UVs[B]-UVs[A], V = UVs[C]-UVs[A];
    const double Det = U.X*V.Y-U.Y*V.X;
    if (FMath::Abs(Det) < 1.e-13) return;
    const FVector Along = ((Positions[B]-Positions[A])*V.Y - (Positions[C]-Positions[A])*U.Y) / Det;
    for (int32 I : {A,B,C})
    {
        Tangents[I].TangentX += Along.GetSafeNormal();
        // Unreal's winding uses AC cross AB for the outward normal.
        Tangents[I].bFlipTangentY = Det > 0.;
    }
}

void FBoxerSurface::RebuildNormals(const FQuat& HeadRotation)
{
    Normals.Reset(Positions.Num());
    for (const FVector& N : HeadNormals) Normals.Add(HeadRotation.RotateVector(N));
    Normals.AddZeroed(Positions.Num()-UpperCount);
    for (int32 I = 0; I < Tangents.Num(); ++I)
    {
        Tangents[I].TangentX = I < UpperCount ? HeadRotation.RotateVector(HeadTangents[I]) : FVector::ZeroVector;
    }
    for (int32 I = 0; I < FlexibleIndices.Num(); I += 3)
    {
        const int32 A = FlexibleIndices[I], B = FlexibleIndices[I+1], C = FlexibleIndices[I+2];
        const FVector N = FVector::CrossProduct(Positions[C]-Positions[A], Positions[B]-Positions[A]);
        Normals[A] += N;
        Normals[B] += N;
        Normals[C] += N;
        if (!UVs.IsEmpty()) AccumulateTangent(A,B,C);
    }
    for (const FIntPoint& Pair : Seams) Normals[Pair.X] += Normals[Pair.Y];
    for (const FIntPoint& Pair : Seams) Normals[Pair.Y] = Normals[Pair.X];
    for (FVector& N : Normals) N = N.GetSafeNormal(UE_SMALL_NUMBER, FVector::UpVector);
    for (int32 I = 0; I < Tangents.Num(); ++I)
    {
        FVector& T = Tangents[I].TangentX;
        T = FVector::VectorPlaneProject(T,Normals[I]);
        if (!T.Normalize())
        {
            FVector Other;
            Normals[I].FindBestAxisVectors(T, Other);
        }
    }
}

void FBoxerSurface::Deform(UProceduralMeshComponent* Mesh, const FBoxerSkeleton& Bones, bool bRed)
{
    using B = FBoxerSkeleton;
    const FTransform& Head = Bones.Pose[B::Head];
    const FTransform& Chest = Bones.Pose[B::Chest];
    const FTransform& Hips = Bones.Pose[B::Pelvis];
    const double Height = FVector::Distance(Hips.GetLocation(),Chest.GetLocation())/43.;
    const double Width = bRed ? 1.085 : .985;
    struct FArm
    {
        FVector RestElbow, Joint;
        FQuat Upper, Lower;
        FVector UpperDelta, LowerDelta;
    } Arms[2];
    for (int32 Side = 0; Side < 2; ++Side)
    {
        const int32 Offset = Side * B::SideStride;
        const FVector Start = Bones.Pose[B::UpperArmL+Offset].GetLocation();
        const FVector End = Bones.Pose[B::GloveL+Offset].GetLocation();
        FArm& A = Arms[Side];
        A.Joint = Bones.Pose[B::LowerArmL+Offset].GetLocation();
        const FVector Mirror(1, Side == 0 ? 1 : -1, 1);
        A.RestElbow = Elbow*Mirror;
        const FVector U = (Elbow-Shoulder)*Mirror, V = (Wrist-Elbow)*Mirror;
        const FVector Upper = A.Joint-Start, Lower = End-A.Joint;
        // Transport the bent arm's orientation with the shoulder. The shortest
        // swing at the elbow avoids a roll discontinuity at full extension.
        const FQuat Rib = Chest.GetRotation();
        A.Upper = FQuat::FindBetweenNormals(Rib.RotateVector(U.GetSafeNormal()), Upper.GetSafeNormal()) * Rib;
        A.Lower = FQuat::FindBetweenNormals(A.Upper.RotateVector(V.GetSafeNormal()), Lower.GetSafeNormal()) * A.Upper;
        A.UpperDelta = Upper - A.Upper.RotateVector(U);
        A.LowerDelta = Lower - A.Lower.RotateVector(V);
    }
    for (int32 I = 0; I < UpperCount; ++I)
    {
        const FPoint& P = Points[I];
        const FVector& V = P.Bind;
        const FVector Skull = Head.TransformPosition(V-HeadCenter);
        if (P.Head == 1.)
        {
            Positions[I] = Skull;
            continue;
        }
        const double Waist = FMath::SmoothStep(25.,40.,-V.Z);
        const FVector Torso = Chest.TransformPosition(V * FVector(bRed ? 1.08 : 1., Width, Height));
        FVector Result = FMath::Lerp(Torso,Hips.TransformPosition(FVector(V.X*.97,V.Y*.93,(V.Z+43.)*Height)),Waist);
        if (P.Arm > 0.)
        {
            const FArm& A = Arms[V.Y < 0 ? 0 : 1];
            const FVector Relative = V - A.RestElbow;
            const double Upper = FVector::DotProduct(Relative,A.RestElbow-Shoulder*FVector(1,V.Y<0?1:-1,1)) /
                (Elbow-Shoulder).SizeSquared();
            const FVector U = Relative * (bRed ? 1.05 : 1.);
            const double Lower = FVector::DotProduct(Relative,(Wrist-Elbow)*FVector(1,V.Y<0?1:-1,1)) /
                (Wrist-Elbow).SizeSquared();
            const double Bend = FMath::Clamp(P.Forearm/P.Arm,0.,1.);
            const FVector Arm = A.Joint + FQuat::Slerp(A.Upper,A.Lower,Bend).RotateVector(U)
                + FMath::Lerp(A.UpperDelta*Upper,A.LowerDelta*Lower,Bend);
            Result = FMath::Lerp(Result,Arm,P.Arm);
        }
        Positions[I] = FMath::Lerp(Result,Skull,P.Head);
    }
    // The leg rows store the cross-section perpendicular to each bone and
    // the distance from the hip. Smoothly rotate the kneecap into the shin.
    for (int32 Side = 0; Side < 2; ++Side)
    {
        const int32 Offset = Side * B::SideStride;
        const FVector Hip = Bones.Pose[B::ThighL+Offset].GetLocation();
        const FVector Knee = Bones.Pose[B::CalfL+Offset].GetLocation();
        const FVector Ankle = Bones.Pose[B::FootL+Offset].TransformPosition(FVector(0,0,8));
        const FQuat Upper = FQuat::FindBetweenNormals(FVector::DownVector,(Knee-Hip).GetSafeNormal());
        const FQuat Lower = FQuat::FindBetweenNormals(FVector::DownVector,(Ankle-Knee).GetSafeNormal());
        for (int32 I = UpperCount; I < Points.Num(); ++I)
        {
            const FPoint& P = Points[I];
            if (int32(P.Head) != Side) continue;
            const double D = -P.Bind.Z;
            const double T = FMath::SmoothStep(34.,52.,D);
            const FVector Center = D < 43. ? FMath::Lerp(Hip,Knee,D/43.) :
                FMath::Lerp(Knee,Ankle,(D-43.)/42.);
            // Compress the part of the sock enclosed by the boot.
            const double Tuck = FMath::SmoothStep(66.,72.,D);
            const FVector Section = FMath::Lerp(FVector(P.Bind.X,P.Bind.Y,0),
                FVector(P.Bind.X*.62,P.Bind.Y*.62,0),Tuck);
            Positions[I] = Center + FQuat::Slerp(Upper,Lower,T).RotateVector(Section);
        }
    }
    RebuildNormals(Head.GetRotation());
    if (!UVs.IsEmpty())
    {
        Mesh->UpdateMeshSection(0,Positions,Normals,UVs,Colors,Tangents);
        return;
    }
    // Keep the vertex color material's emissive contribution low in the
    // sockets and under the chin. Shape the bounce from the canvas and
    // rim from the windows with the deformed, world-oriented normals.
    const FQuat ToLocal = Mesh->GetComponentQuat().Inverse();
    const FVector Key = ToLocal.RotateVector(FVector(-.30,.54,.79));
    const FVector Rim = ToLocal.RotateVector(FVector(.14,-.89,.43));
    const FVector Half = ToLocal.RotateVector(FVector(-.16,.83,.53));
    for (int32 I = 0; I < Normals.Num(); ++I)
    {
        const FVector& N = Normals[I];
        const double K = FMath::Max(0., .22+.78*FVector::DotProduct(Key,N));
        const double R = FMath::Max(0., FVector::DotProduct(Rim,N));
        const double H = FMath::Max(0., FVector::DotProduct(Half,N));
        const double H4 = FMath::Square(H*H);
        const FColor& C = Colors[I];
        const double Sheen = (7./255.)*C.A*FMath::Square(H4*H4);
        const double Diffuse = .119 + .348*K + .035*(N.Z+1.);
        const double Edge = .3*R*R;
        auto Channel = [](double X) { return uint8(FMath::Clamp(X+.5, 0., 255.)); };
        Shaded[I] = FColor(Channel(C.R*(Diffuse+.65*Edge)+Sheen),
                           Channel(C.G*(Diffuse+.91*Edge)+Sheen),
                           Channel(C.B*(Diffuse+1.36*Edge)+Sheen+Edge*5.));
    }
    Mesh->UpdateMeshSection(0,Positions,Normals,{},Shaded,{});
}
