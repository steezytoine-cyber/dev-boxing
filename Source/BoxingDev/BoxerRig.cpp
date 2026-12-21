#include "BoxerRig.h"
#include "BoxerSurface.h"

#include "Components/PointLightComponent.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "ProceduralMeshComponent.h"

namespace
{
enum EPart
{
    Trunks, Chest,
    LeadThigh, LeadShin, LeadBoot, LeadForearm, LeadMitt,
    RearThigh, RearShin, RearBoot, RearForearm, RearMitt,
    PartCount
};
constexpr int32 SideStride = RearThigh - LeadThigh;
constexpr int32 Segments = 16;
constexpr float StepDuration = 0.135f;

struct FSlice
{
    float Height;
    float Depth;
    float Width;
    float Forward = 0.f;
};

// Build anatomical contours once, grouped by material. Local +Z runs along the bone.
struct FContours
{
    TArray<FVector> Points;
    TArray<FVector> Normals;
    TArray<int32> Indices;

    void Loft(std::initializer_list<FSlice> Profile, FVector Offset = FVector::ZeroVector)
    {
        const int32 Base = Points.Num();
        const int32 Levels = static_cast<int32>(Profile.size());
        for (int32 Level = 0; Level < Levels; ++Level)
        {
            const FSlice& Ring = Profile.begin()[Level];
            const FSlice& Prev = Profile.begin()[FMath::Max(0, Level - 1)];
            const FSlice& Next = Profile.begin()[FMath::Min(Level + 1, Levels - 1)];
            for (int32 Index = 0; Index < Segments; ++Index)
            {
                const float Angle = 2.f * PI * Index / Segments;
                const float X = FMath::Cos(Angle);
                const float Y = FMath::Sin(Angle);
                Points.Add(Offset + FVector(Ring.Forward + Ring.Depth * X, Ring.Width * Y, Ring.Height));
                const FVector Around(-Ring.Depth * Y, Ring.Width * X, 0);
                const FVector Along(Next.Forward - Prev.Forward + (Next.Depth - Prev.Depth) * X,
                                    (Next.Width - Prev.Width) * Y, Next.Height - Prev.Height);
                Normals.Add(FVector::CrossProduct(Around, Along).GetSafeNormal());
                if (Level > 0)
                {
                    const int32 A = Base + (Level - 1) * Segments + Index;
                    const int32 B = Base + (Level - 1) * Segments + (Index + 1) % Segments;
                    Indices.Append({A, A + Segments, B, B, A + Segments, B + Segments});
                }
            }
        }
        const int32 Top = Base + (Levels - 1) * Segments;
        for (int32 I = 1; I < Segments - 1; ++I)
        {
            Indices.Append({Base, Base + I, Base + I + 1, Top, Top + I + 1, Top + I});
        }
    }

    void Oval(FVector Center, float Depth, float Width, float Height)
    {
        Loft({{-Height, .05f, .05f}, {-.72f*Height, .7f*Depth, .7f*Width},
              {0, Depth, Width}, {.72f*Height, .7f*Depth, .7f*Width}, {Height, .05f, .05f}}, Center);
    }

    // Bake shallow diagonal folds into the cut once. The normals then travel
    // with the same joint frames as the cloth, including during stance swaps.
    void Crease(double Size)
    {
        for (FVector& Point : Points)
        {
            const double Angle = FMath::Atan2(Point.Y, Point.X);
            const double Pleat = FMath::Sin(5 * Angle + .19 * Point.Z)
                + .55 * FMath::Sin(3 * Angle - .42 * Point.Z);
            Point += Point.GetSafeNormal2D() * (Size * Pleat);
        }
        for (int32 I = Segments; I < Points.Num() - Segments; ++I)
        {
            const int32 Row = I - I % Segments;
            const FVector Across = Points[Row + (I+1)%Segments] - Points[Row + (I+Segments-1)%Segments];
            Normals[I] = FVector::CrossProduct(Across, Points[I+Segments] - Points[I-Segments]).GetSafeNormal();
        }
    }

    void CreateSection(UProceduralMeshComponent* Part, UMaterialInterface* Material) const
    {
        const int32 Section = Part->GetNumSections();
        Part->CreateMeshSection(Section, Points, Indices, Normals, {}, {}, {}, false);
        Part->SetMaterial(Section, Material);
    }

    void Finish(UProceduralMeshComponent* Part, UMaterialInterface* Material)
    {
        CreateSection(Part, Material);
        Points.Reset();
        Normals.Reset();
        Indices.Reset();
    }
};

const FContours& Joggers()
{
    static const FContours Fit = []
    {
        FContours Cloth;
        Cloth.Loft({{-5,7,7}, {1,11,10}, {7,12.1f,10.6f}, {12,12,10.3f},
            {18,11.5f,9.8f}, {24,10.3f,9.1f}, {31,8.7f,8}, {36,7.2f,7.2f},
            {39,6.7f,6.8f}, {43,6.9f,6.6f}, {47,6.4f,6.1f}, {51,7.2f,6.4f},
            {56,7.7f,6.9f}, {60,7.2f,6.5f}, {66,5.8f,5.8f}, {70,5,5},
            {73,4.8f,4.8f}, {77,4,4}});
        Cloth.Crease(.24);
        return Cloth;
    }();
    return Fit;
}

void FitCloth(UProceduralMeshComponent* Part, const FContours& Cut, const FVector& Start,
              const FVector& Hinge, const FVector& End, double Upper, double Lower)
{
    const FVector A = (Hinge - Start) / Upper;
    const FVector B = (End - Hinge) / Lower;
    const FQuat Root = FRotationMatrix::MakeFromZY(A, FVector::RightVector).ToQuat();
    const FQuat Tip = FQuat::FindBetweenNormals(A.GetSafeNormal(), B.GetSafeNormal()) * Root;
    TArray<FVector> Points, Normals;
    Points.Reserve(Cut.Points.Num());
    Normals.Reserve(Cut.Points.Num());
    for (int32 I = 0; I < Cut.Points.Num(); I += Segments)
    {
        const double D = Cut.Points[I].Z - Upper;
        const double Blend = FMath::SmoothStep(-10., 10., D);
        const FQuat Frame = FQuat::Slerp(Root, Tip, Blend);
        const FVector Center = Hinge + (D < 0 ? A : B) * D;
        for (int32 J = I; J < I + Segments; ++J)
        {
            Points.Add(Center + Frame.RotateVector(FVector(Cut.Points[J].X, Cut.Points[J].Y, 0)));
            Normals.Add(Frame.RotateVector(Cut.Normals[J]));
        }
    }
    Part->UpdateMeshSection(0, Points, Normals, {}, {}, {});
}

void Tint(UMaterialInstanceDynamic* Material, const FLinearColor& Color)
{
    Material->SetVectorParameterValue(TEXT("Color"), Color);
}

// Bend a two-link chain toward its pole, keeping both lengths until fully extended.
FVector Joint(const FVector& Start, const FVector& End, const FVector& Pole, float Upper, float Lower)
{
    const FVector Axis = (End - Start).GetSafeNormal();
    const double Span = FMath::Max(1., FVector::Distance(Start, End));
    const double Along = (Span * Span + Upper * Upper - Lower * Lower) / (2. * Span);
    const double Bend = FMath::Sqrt(FMath::Max(0., Upper * Upper - Along * Along));
    return Start + Axis * Along + FVector::VectorPlaneProject(Pole, Axis).GetSafeNormal() * Bend;
}
}

void UBoxerRig::Build()
{
    UMaterialInterface* Base = LoadObject<UMaterialInterface>(
        nullptr, TEXT("/Engine/BasicShapes/BasicShapeMaterial.BasicShapeMaterial"));
    auto Paint = [this, Base](FLinearColor Color)
    {
        UMaterialInstanceDynamic* Material = UMaterialInstanceDynamic::Create(Base, this);
        Tint(Material, Color);
        return Material;
    };
    Kit = Paint(FLinearColor(.01f, .085f, .52f));
    Belt = Paint(FLinearColor(.93f, .84f, .64f));
    auto* Binding = Paint(FLinearColor(.012f, .017f, .026f));
    auto* Ivory = Paint(FLinearColor(.88f, .83f, .70f));
    auto* Leather = Paint(FLinearColor(.022f, .028f, .045f));

    for (int32 Index = 0; Index < PartCount; ++Index)
    {
        auto* Part = NewObject<UProceduralMeshComponent>(GetOwner());
        Part->SetupAttachment(this);
        Part->SetCollisionEnabled(ECollisionEnabled::NoCollision);
        Part->SetCanEverAffectNavigation(false);
        Part->RegisterComponent();
        Parts.Add(Part);
    }

    auto* Pants = Paint(FLinearColor(.029f, .038f, .058f));
    // Give fabric and leather different highlights.
    Pants->SetScalarParameterValue(TEXT("Roughness"), .89f);
    Kit->SetScalarParameterValue(TEXT("Roughness"), .36f);
    Leather->SetScalarParameterValue(TEXT("Roughness"), .49f);
    Binding->SetScalarParameterValue(TEXT("Roughness"), .76f);
    FContours Shape;
    Shape.Loft({{-9,8,13}, {-6,13,17,-2}, {0,14,18,-2}, {7,12,16,-1}});
    Shape.Finish(Parts[Trunks], Pants);
    Shape.Loft({{3,14,18,-1}, {4,14.4f,18.3f,-1}, {8,13,16}, {9,12.5f,15.8f}});
    Shape.Finish(Parts[Trunks], Belt);

    BuildProfile(false);
    // Low, soft bounce for the eyes and underside of the jaw. This only
    // illuminates the skin channel and never changes the canvas or ropes.
    Parts[Chest]->SetLightingChannels(true, true, false);
    auto* Bounce = NewObject<UPointLightComponent>(GetOwner());
    Bounce->SetupAttachment(this);
    Bounce->SetRelativeLocation(FVector(72,0,138));
    Bounce->SetLightingChannels(false,true,false);
    Bounce->SetUseInverseSquaredFalloff(false);
    Bounce->SetLightFalloffExponent(2.f);
    Bounce->SetAttenuationRadius(142.f);
    Bounce->SetCastShadows(false);
    Bounce->SetLightColor(FLinearColor(1.f,.90f,.84f));
    Bounce->SetIntensity(1.85f);
    Bounce->RegisterComponent();

    for (int32 Side = 0; Side < 2; ++Side)
    {
        const int32 Offset = Side * SideStride;
        const float Sign = Side == 0 ? -1.f : 1.f;
        Joggers().CreateSection(Parts[LeadThigh + Offset], Pants);
        Shape.Loft({{26,5.8f,5.9f}, {29,5.7f,5.8f}, {36,5,4.7f}, {43,5.1f,4.7f}});
        Shape.Finish(Parts[LeadShin + Offset], Leather);
        Shape.Loft({{26,5.95f,6.05f}, {27.2f,6,6.05f}});
        Shape.Loft({{28.5f,5.95f,6}, {29.1f,5.9f,5.9f}});
        Shape.Finish(Parts[LeadShin + Offset], Ivory);
        Shape.Loft({{1,13.2f,5.4f,4.4f}, {2.7f,13.4f,5.6f,4.5f}, {4,13.1f,5.5f,4.5f},
                    {5.6f,11.9f,5.3f,3.7f}, {7,9,5.1f,2}, {10,6.5f,4.9f,.5f},
                    {13,5.7f,4.8f}, {17,5.4f,4.9f}});
        Shape.Finish(Parts[LeadBoot + Offset], Leather);
        Shape.Loft({{0,12.9f,5.4f,4.7f}, {1,13.5f,5.8f,4.5f}, {1.8f,13.4f,5.7f,4.5f}});
        for (int32 I = 0; I < 3; ++I)
        {
            Shape.Loft({{2.2f,.62f,.36f,2}, {6.4f,.63f,.35f,-1}}, FVector(3+2*I,Sign*5.25,0));
        }
        for (float Height : {7.f, 9.f, 11.f})
        {
            Shape.Oval(FVector(15.9 - Height * .97f, 0, Height), .84f, 3.4f, .34f);
        }
        Shape.Finish(Parts[LeadBoot + Offset], Ivory);

        Shape.Loft({{19,5.8f,5.8f}, {23,5.6f,5.6f}, {27,5,5}});
        Shape.Finish(Parts[LeadForearm + Offset], Leather);
        // Bound leather cuff, contrasting wrist patch and rolled palm.
        Shape.Loft({{-16,5.6f,5.6f}, {-15,6.6f,6.6f}, {-8,6.6f,6.6f}, {-7,6,6}});
        Shape.Oval(FVector(-2,-Sign*2.3,-2), 3.7f,4.3f,4.7f);
        Shape.Finish(Parts[LeadMitt + Offset], Binding);
        Shape.Loft({{-15,6.7f,6.7f}, {-14,6.8f,6.8f}});
        Shape.Loft({{-9.5f,6.7f,6.7f}, {-8,6.7f,6.7f}});
        Shape.Oval(FVector(0,Sign*6.5,-11.7), 3.6f,.6f,2.1f);
        Shape.Finish(Parts[LeadMitt + Offset], Ivory);
        Shape.Loft({{-10,5.8f,6}, {-5,8,7}, {1,10,9}, {6,9,8}, {9,6,6}, {10,2,2}});
        Shape.Oval(FVector(3, -Sign * 6, -2), 5.2f, 4.1f, 6.3f);
        Shape.Finish(Parts[LeadMitt + Offset], Kit);
        Feet[Side] = StancePoint(Side);
    }
}

void UBoxerRig::BuildProfile(bool bRed)
{
    Surface = MakeShared<FBoxerSurface>();
    if (!Surface->Load(Parts[Chest], bRed))
    {
        UE_LOG(LogTemp, Error, TEXT("Could not load boxer anatomy or vertex color material"));
        Surface.Reset();
    }
}

void UBoxerRig::SetRedCorner()
{
    bRedCorner = true;
    Bones.Reference = FReferenceSkeleton();
    BuildProfile(true);
    Tint(Kit, FLinearColor(.52f, .012f, .01f));
    Tint(CastChecked<UMaterialInstanceDynamic>(Parts[Trunks]->GetMaterial(0)),
         FLinearColor(.068f, .056f, .052f));
}

void UBoxerRig::SetImpactColor(FLinearColor Color)
{
    Tint(Belt, Color);
}

FVector UBoxerRig::InStance(FVector Point) const
{
    if (bSouthpaw)
    {
        Point.Y = -Point.Y;
    }
    return Point;
}

void UBoxerRig::SwapFeet()
{
    bSouthpaw = !bSouthpaw;
    SwitchTime = 0.f;
}

FVector UBoxerRig::StancePoint(int32 Side) const
{
    const bool bLead = Side == (bSouthpaw ? 1 : 0);
    const FVector Anchor = InStance(bLead ? FVector(24,-16,0) : FVector(-26,16,0));
    FVector Point = GetComponentTransform().TransformPosition(Anchor);
    Point.X = FMath::Clamp(Point.X, -284., 284.);
    Point.Y = FMath::Clamp(Point.Y, -284., 284.);
    return Point;
}

void UBoxerRig::Step(float DeltaSeconds, const FVector& WorldVelocity)
{
    SwitchTime = FMath::Min(SwitchDuration, SwitchTime + DeltaSeconds);
    Breath = FMath::Fmod(Breath + DeltaSeconds * 3.1f, 2.f * PI);
    if (MovingFoot == INDEX_NONE)
    {
        const double LeftError = FVector::Dist2D(Feet[0], StancePoint(0));
        const double RightError = FVector::Dist2D(Feet[1], StancePoint(1));
        const bool bWalking = WorldVelocity.SizeSquared2D() > 25;
        if (FMath::Max(LeftError, RightError) < (bWalking ? 4. : 0.5))
        {
            return;
        }
        // Choose the opening foot by direction. A small turn toward the opponent
        // otherwise makes the outside boot appear farther from its stance.
        if (bWalking && FMath::Max(LeftError, RightError) < 8.)
        {
            const FVector Direction = GetComponentTransform().InverseTransformVectorNoScale(WorldVelocity);
            const float Forward = bSouthpaw ? -Direction.X : Direction.X;
            MovingFoot = Forward - Direction.Y >= 0 ? 0 : 1;
        }
        else if (ChangingStance() && FMath::Min(LeftError, RightError) > 25.)
        {
            // Step the old lead foot back first, then bring the new lead forward.
            MovingFoot = bSouthpaw ? 0 : 1;
        }
        else
        {
            MovingFoot = LeftError > RightError ? 0 : 1;
        }
        LiftOff = Feet[MovingFoot];
        Landing = StancePoint(MovingFoot) + WorldVelocity * StepDuration * 1.4f;
        Landing.X = FMath::Clamp(Landing.X, -284., 284.);
        Landing.Y = FMath::Clamp(Landing.Y, -284., 284.);
        StepPhase = 0.f;
    }
    StepPhase = FMath::Min(1.f, StepPhase + DeltaSeconds / StepDuration);
    Lift = 4.f * StepPhase * (1.f - StepPhase);
    Feet[MovingFoot] = FMath::Lerp(LiftOff, Landing, FMath::SmoothStep(0.f, 1.f, StepPhase));
    Feet[MovingFoot].Z += Lift * 5.f;
    if (StepPhase >= 1.f)
    {
        MovingFoot = INDEX_NONE;
    }
}

void UBoxerRig::Pose(const FTransform& Body, const FVector& Head, const FVector& LeadHand,
                     const FVector& RearHand, EBoxingPunch Punch, float Extension,
                     float Dip, float Windup, const FVector& Reaction, bool bBodyImpact)
{
    const bool bRear = IsRearPunch(Punch);
    const float Mirror = bSouthpaw ? -1.f : 1.f;
    const float Stance = Mirror * (2 * SwitchBlend() - 1);
    const float Hook = IsHookPunch(Punch) ? Extension : 0.f;
    const float Upper = IsUppercutPunch(Punch) ? Extension : 0.f;
    const double Fold = bBodyImpact ? FMath::Max(0., -Reaction.Z / 9.) : 0.;
    const double TwistBack = Reaction.Y * 1.4;
    const float Sway = 1.2f * FMath::Sin(Breath + (bRedCorner ? 1.7f : 0.f));
    // Pivot first, transfer weight through the pelvis, then bring the shoulder through.
    const float Push = 1.f - FMath::Square(1.f - Extension);
    const float Turn = FMath::Lerp(Extension, Push, .42f);
    const float RearDrive = bRear ? Push : 0.f;
    const float Direction = bRear ? -Mirror : Mirror;
    const float HipTurn = (bRear ? 35.f : 11.f) * Push + 13 * Hook - 11 * Windup;
    const float ChestTurn = (bRear ? 60.f : 32.f) * Turn + 11 * Hook - 16 * Windup;
    const float Shift = MovingFoot == INDEX_NONE ? 0.f : (MovingFoot == 0 ? 1.f : -1.f) * Lift;
    const FVector Hip((bRear ? 6 : 4) * Push - 2 * Windup, 3 * Shift - Mirror * 3 * RearDrive,
                      84 - 2 * Lift + RearDrive - Dip * .8f - 2 * Windup - 4 * Fold);
    const FVector Shoulder = Body.TransformPosition(FVector(
        6 + (bRear ? 9 : 5) * Turn + 3 * Upper - 3 * Windup + Reaction.X * .53,
        2 * Shift - Mirror * 2 * RearDrive + Reaction.Y * .42,
        29 + Sway - Lift + 3 * RearDrive + 3 * Upper + Reaction.Z * .52 - 2 * Fold - 2 * Windup));
    const FVector Spine = (Shoulder - Hip).GetSafeNormal();
    const FQuat Twist(FVector::UpVector, FMath::DegreesToRadians(18 * Stance + Direction * ChestTurn + TwistBack));
    const FQuat RibRotation = FQuat::FindBetweenNormals(FVector::UpVector, Spine) * Twist;
    const FRotator HipRotation(0, 10 * Stance + Direction * HipTurn, 0);
    using B = FBoxerSkeleton;
    Bones.Set(B::Root, FTransform::Identity);
    Bones.Set(B::Pelvis, FTransform(HipRotation, Hip));
    Bones.Set(B::Spine, FTransform(FQuat::Slerp(HipRotation.Quaternion(), RibRotation, .5),
                                   FMath::Lerp(Hip, Shoulder, .45)));
    Bones.Set(B::Chest, FTransform(RibRotation, Shoulder));
    Parts[Trunks]->SetRelativeTransform(Bones.Pose[B::Pelvis]);
    auto Segment = [](FVector Start, FVector End)
    {
        return FTransform(FRotationMatrix::MakeFromZY(End - Start, FVector::RightVector).ToQuat(), Start);
    };
    auto Fit = [this](int32 Part, int32 Bone, double Length, double Rest)
    {
        FTransform T = Bones.Pose[Bone];
        T.SetScale3D(FVector(1, 1, Length / Rest));
        Parts[Part]->SetRelativeTransform(T);
    };
    Bones.Set(B::Neck, Segment(Shoulder, Head));
    Bones.Set(B::Head, FTransform(Body.GetRotation() *
        FRotator(-14 - 4 * Turn + 2 * Reaction.Z - Reaction.X, -5 * Stance + 2.5 * Reaction.Y,
                 Reaction.Y * .9).Quaternion(), Head));
    for (int32 Side = 0; Side < 2; ++Side)
    {
        const int32 Offset = Side * SideStride;
        const float Sign = Side == 0 ? -1.f : 1.f;
        const FVector Plant = GetComponentTransform().InverseTransformPosition(Feet[Side]);
        const bool bRearSide = Side == (bSouthpaw ? 0 : 1);
        const float Pivot = bRearSide ? RearDrive : (Punch == EBoxingPunch::LeadHook ? .7f * Push : 0.f);
        const FRotator Rest(0, Sign * 19.5f + Stance * 12.5f, 0);
        const FRotator Boot(-15 * Pivot, Rest.Yaw - Sign * 34 * Pivot, 0);
        // Rotate around the toe so the heel lifts without sliding the forefoot.
        const FVector Toe(18, 0, 0);
        const FVector Sole = Plant + Rest.RotateVector(Toe) - Boot.RotateVector(Toe);
        const FVector Ankle = Sole + Boot.RotateVector(FVector(0, 0, 8));
        const FVector Socket = Hip + HipRotation.RotateVector(FVector(0, Sign * 9, 0));
        const FVector Knee = Joint(Socket, Ankle, FVector(1, Sign * (.45f - .38f * Pivot), 0), 43, 42);
        const int32 Limb = Side * B::SideStride;
        Bones.Set(B::ThighL + Limb, Segment(Socket, Knee));
        Bones.Set(B::CalfL + Limb, Segment(Knee, Ankle));
        Bones.Set(B::FootL + Limb, FTransform(Boot, Sole));
        Bones.Attach(B::BallL + Limb, FTransform(Toe));
        FitCloth(Parts[LeadThigh + Offset], Joggers(), Socket, Knee, Ankle, 43, 42);
        Fit(LeadShin + Offset, B::CalfL + Limb, (Ankle - Knee).Size(), 42);
        Parts[LeadBoot + Offset]->SetRelativeTransform(Bones.Pose[B::FootL + Limb]);

        // Clavicle rolls toward the chin on guard and protracts on extension.
        const float Drive = bRearSide == bRear ? Push : 0.f;
        const FVector& TargetHand = bRearSide ? RearHand : LeadHand;
        const double Cover = FMath::SmoothStep(142., 153., TargetHand.Z) *
            (1. - FMath::SmoothStep(26., 48., TargetHand.X));
        Bones.Attach(B::ClavicleL + Limb, FTransform(FRotator(0, -Sign * (10 * Drive + 4 * Cover), 0),
            FVector(1.5 * Drive, Sign * 4, 2.7 * Drive + 2.5 * Cover)));
        const FVector Arm = Bones.Pose[B::ClavicleL + Limb].TransformPosition(FVector(0, Sign * (bRedCorner ? 17 : 14), 0));
        const FVector& Glove = bRearSide ? RearHand : LeadHand;
        const bool bPunchingArm = bRearSide == bRear;
        const float Flare = bPunchingArm && IsHookPunch(Punch) ? Push : 0.f;
        const float Tuck = bPunchingArm ? Upper : 0.f;
        const FVector Pole(-.16f - .45f * Tuck, Sign * (.32f + Flare - .19f * Tuck), -1 + .94f * Flare);
        const FVector Elbow = Joint(Arm, Glove, Pole, 31, 36);
        Bones.Set(B::UpperArmL + Limb, Segment(Arm, Elbow));
        Bones.Set(B::LowerArmL + Limb, Segment(Elbow, Glove));
        Fit(LeadForearm + Offset, B::LowerArmL + Limb, (Glove - Elbow).Size(), 36);
        const FQuat Wrist = FRotationMatrix::MakeFromZY(Glove - Elbow, FVector::RightVector).ToQuat();
        const float Roll = bPunchingArm ? Sign * (IsUppercutPunch(Punch) ? -48.f : 65.f) * Extension : 0.f;
        Bones.Set(B::HandL + Limb, FTransform(Wrist, Glove - Wrist.GetAxisZ() * 12.));
        Bones.Attach(B::GloveL + Limb, FTransform(FQuat(FVector::UpVector, FMath::DegreesToRadians(Roll)),
                                                FVector(0,0,12)));
        Parts[LeadMitt + Offset]->SetRelativeTransform(Bones.Pose[B::GloveL + Limb]);
    }
    Bones.Bind();
    if (Surface) Surface->Deform(Parts[Chest], Bones, bRedCorner);
}
