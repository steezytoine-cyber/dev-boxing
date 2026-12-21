#include "BoxerRig.h"

#include "Materials/MaterialInstanceDynamic.h"
#include "ProceduralMeshComponent.h"

namespace
{
enum EPart
{
    Trunks, Chest, Face, Neck,
    LeadThigh, LeadShin, LeadBoot, LeadUpperArm, LeadForearm, LeadMitt,
    RearThigh, RearShin, RearBoot, RearUpperArm, RearForearm, RearMitt,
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

    void Finish(UProceduralMeshComponent* Part, UMaterialInterface* Material)
    {
        const int32 Section = Part->GetNumSections();
        Part->CreateMeshSection(Section, Points, Indices, Normals, {}, {}, {}, false);
        Part->SetMaterial(Section, Material);
        Points.Reset();
        Normals.Reset();
        Indices.Reset();
    }
};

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
    Skin = Paint(FLinearColor(.34f, .135f, .068f));
    Kit = Paint(FLinearColor(.018f, .13f, .75f));
    Belt = Paint(FLinearColor(.93f, .84f, .64f));
    auto* Ink = Paint(FLinearColor(.012f, .009f, .011f));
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

    FContours Shape;
    Shape.Loft({{-11,10,15}, {-6,14,18,-2}, {2,14,18,-2}, {10,11,15}});
    Shape.Finish(Parts[Trunks], Kit);
    Shape.Loft({{5,13,17,-1}, {6,13,17,-1}, {12,12,16}, {13,11,15}});
    Shape.Finish(Parts[Trunks], Belt);

    Shape.Loft({{5,10,14}, {14,11,15}, {20,11,15}, {28,12,17}, {35,13,20},
                {42,13,21}, {47,10,20,-1}, {51,8,12,-1}, {53,6,7}});
    for (float Sign : {-1.f, 1.f})
    {
        Shape.Oval(FVector(9.6, Sign * 8, 38), 5.2f, 10.f, 7.f);
        Shape.Oval(FVector(0, Sign * 19, 43), 8.6f, 8.2f, 9.3f);
        Shape.Oval(FVector(10, Sign * 4.1, 26), 2.7f, 4.3f, 4.1f);
        Shape.Oval(FVector(10, Sign * 4.1, 19), 2.f, 4.1f, 3.7f);
    }
    Shape.Finish(Parts[Chest], Skin);
    Shape.Loft({{0,7,7}, {5,6,6}, {13,6,6}, {18,7,7}});
    Shape.Finish(Parts[Neck], Skin);

    Shape.Loft({{-12,3,4,5}, {-10,6,7,3}, {-6,8,8,1}, {-1,9.8f,8.6f},
                {4,10,8.5f,-.5f}, {8,9,8,-1}, {11,6,6,-1}, {12,2,2,-1}});
    Shape.Loft({{-4,1.5f,2,10}, {-3,2,2,10}, {2,.7f,1,9}});
    for (float Sign : {-1.f, 1.f})
    {
        Shape.Oval(FVector(-1, Sign * 8.3, -1), 1.9f, 1.1f, 3.1f);
    }
    Shape.Finish(Parts[Face], Skin);
    Shape.Loft({{3,9.7f,8.6f,-1}, {6,10.1f,9,-1}, {10,8,7.6f,-1}, {12,5,5,-1}, {13,1,1,-1}});
    Shape.Loft({{-12.5f,3,4,5}, {-11,6,6.7f,3}, {-8,7.7f,7.8f,1.5f}});
    for (float Sign : {-1.f, 1.f})
    {
        Shape.Oval(FVector(8.65, Sign * 3.8, 1.8), 1.1f, 2.6f, .55f);
        Shape.Oval(FVector(8.9, Sign * 3.8, .2), .75f, 1.45f, .5f);
    }
    Shape.Oval(FVector(9, 0, -6), .65f, 2.6f, .42f);
    Shape.Finish(Parts[Face], Ink);

    for (int32 Side = 0; Side < 2; ++Side)
    {
        const int32 Offset = Side * SideStride;
        const float Sign = Side == 0 ? -1.f : 1.f;
        Shape.Loft({{14,9,8}, {25,10,9}, {34,7.4f,7}, {42,6,6}, {45,4,5}});
        Shape.Finish(Parts[LeadThigh + Offset], Skin);
        Shape.Loft({{-3,10,9}, {6,13,11}, {19,12.5f,11}, {25,11,10}});
        Shape.Finish(Parts[LeadThigh + Offset], Kit);
        Shape.Loft({{23,11.7f,10.6f}, {25.5f,11.4f,10.4f}});
        Shape.Finish(Parts[LeadThigh + Offset], Ivory);

        Shape.Loft({{-4,4,4}, {1,6.4f,6.4f}, {12,7,6.3f}, {20,6.3f,5.7f}, {33,4,4}, {42,3.5f,3.5f}});
        Shape.Finish(Parts[LeadShin + Offset], Skin);
        Shape.Loft({{23,5.9f,5.5f}, {30,5,5}, {43,5,5}});
        Shape.Finish(Parts[LeadShin + Offset], Leather);
        Shape.Loft({{23,6.1f,5.7f}, {25,5.9f,5.6f}});
        Shape.Finish(Parts[LeadShin + Offset], Kit);
        Shape.Loft({{1,13,5.5f,5}, {4,13.5f,6,5}, {7,12,5.7f,4}, {10,7,5}, {15,5,5}});
        Shape.Finish(Parts[LeadBoot + Offset], Leather);
        Shape.Loft({{0,13.2f,5.7f,5}, {2,13.7f,6.1f,5}});
        for (float Height : {7.f, 9.f, 11.f})
        {
            Shape.Oval(FVector(15 - Height * .82f, 0, Height), 1.3f, 4, .5f);
        }
        Shape.Finish(Parts[LeadBoot + Offset], Ivory);

        Shape.Loft({{-5,4,4}, {0,8,8}, {8,8.6f,8}, {16,7.7f,7}, {24,6,5.8f}, {31,4.8f,5}, {34,3,3}});
        Shape.Finish(Parts[LeadUpperArm + Offset], Skin);
        Shape.Loft({{-3,3,3}, {0,5.3f,5}, {6,6.3f,6}, {14,5.5f,5}, {23,3.8f,3.5f}, {31,3.6f,3.6f}});
        Shape.Finish(Parts[LeadForearm + Offset], Skin);
        Shape.Loft({{-15,5,5}, {-12,6,6}, {-7,6,6}});
        Shape.Finish(Parts[LeadMitt + Offset], Ivory);
        Shape.Loft({{-10,5.8f,6}, {-5,8,7}, {1,10,9}, {6,9,8}, {9,6,6}, {10,2,2}});
        Shape.Oval(FVector(3, -Sign * 6, -2), 5.2f, 4.1f, 6.3f);
        Shape.Finish(Parts[LeadMitt + Offset], Kit);
        Feet[Side] = StancePoint(Side);
    }
}

void UBoxerRig::SetRedCorner()
{
    Tint(Kit, FLinearColor(.74f, .036f, .02f));
    Tint(Skin, FLinearColor(.59f, .30f, .17f));
}

void UBoxerRig::SetImpactColor(FLinearColor Color)
{
    Tint(Belt, Color);
}

FVector UBoxerRig::StancePoint(int32 Side) const
{
    const FVector Anchor = Side == 0 ? FVector(21,-15,0) : FVector(-22,15,0);
    FVector Point = GetComponentTransform().TransformPosition(Anchor);
    Point.X = FMath::Clamp(Point.X, -284., 284.);
    Point.Y = FMath::Clamp(Point.Y, -284., 284.);
    return Point;
}

void UBoxerRig::Step(float DeltaSeconds, const FVector& WorldVelocity)
{
    Breath = FMath::Fmod(Breath + DeltaSeconds * 3.1f, 2.f * PI);
    if (MovingFoot == INDEX_NONE)
    {
        const double LeadError = FVector::Dist2D(Feet[0], StancePoint(0));
        const double RearError = FVector::Dist2D(Feet[1], StancePoint(1));
        const bool bWalking = WorldVelocity.SizeSquared2D() > 25;
        if (FMath::Max(LeadError, RearError) < (bWalking ? 4. : 0.5))
        {
            return;
        }
        // Choose the opening foot by direction. A small turn toward the opponent
        // otherwise makes the outside boot appear farther from its stance.
        if (bWalking && FMath::Max(LeadError, RearError) < 8.)
        {
            const FVector Direction = GetComponentTransform().InverseTransformVectorNoScale(WorldVelocity);
            MovingFoot = Direction.X - Direction.Y >= 0 ? 0 : 1;
        }
        else
        {
            MovingFoot = LeadError > RearError ? 0 : 1;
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
                     float Dip, float Impact, bool bBodyImpact)
{
    const float Lead = IsRearPunch(Punch) ? 0.f : Extension;
    const float Rear = IsRearPunch(Punch) ? Extension : 0.f;
    const float Hook = IsHookPunch(Punch) ? Extension : 0.f;
    const float Upper = IsUppercutPunch(Punch) ? Extension : 0.f;
    const float Fold = bBodyImpact ? Impact : 0.f;
    const float Sway = 1.6f * FMath::Sin(Breath);
    // The rear heel and hips start the turn before the punching shoulder comes through.
    const float Drive = 1.f - FMath::Square(1.f - Rear);
    const FVector Hip(4 * Lead + 6 * Drive, -3 * Drive, 84 - 2 * Lift + Drive - Dip * .8f);
    const FVector Shoulder = Body.TransformPosition(
        FVector(4 + 5 * Lead + 9 * Rear, -2 * Drive, 29 + Sway - Lift + 3 * Rear + 3 * Upper - 5 * Fold));
    const FVector Spine = (Shoulder - Hip).GetSafeNormal();
    const float HookTurn = IsRearPunch(Punch) ? -Hook : Hook;
    const FQuat Twist(FVector::UpVector, FMath::DegreesToRadians(18.f + 32.f * Lead - 60.f * Rear + 11.f * HookTurn));
    const FQuat RibRotation = FQuat::FindBetweenNormals(FVector::UpVector, Spine) * Twist;
    const FRotator HipRotation(0, 10 + 11 * Lead - 35 * Drive + 13 * HookTurn, 0);
    Parts[Trunks]->SetRelativeLocationAndRotation(Hip, HipRotation);
    Parts[Chest]->SetRelativeTransform(FTransform(RibRotation, Hip, FVector(1,1,(Shoulder-Hip).Size()/43.)));

    auto Link = [this](int32 Index, FVector Start, FVector End, double RestLength)
    {
        const FVector Axis = End - Start;
        const FQuat Rotation = FRotationMatrix::MakeFromZY(Axis, FVector::RightVector).ToQuat();
        Parts[Index]->SetRelativeTransform(FTransform(Rotation, Start, FVector(1,1,Axis.Size()/RestLength)));
    };
    Link(Neck, Shoulder, Head, 24);
    Parts[Face]->SetRelativeLocationAndRotation(Head, Body.GetRotation() *
        FRotator(-11 + Impact * 15 - Fold * 26, -5, 0).Quaternion());

    for (int32 Side = 0; Side < 2; ++Side)
    {
        const int32 Offset = Side * SideStride;
        const float Sign = Side == 0 ? -1.f : 1.f;
        const FVector Plant = GetComponentTransform().InverseTransformPosition(Feet[Side]);
        const float Pivot = Side == 1 ? Drive : (Punch == EBoxingPunch::LeftHook ? .7f * Hook : 0.f);
        const FRotator Rest(0, Side == 0 ? -7.f : 32.f, 0);
        const FRotator Boot(-15 * Pivot, Rest.Yaw - Sign * 34 * Pivot, 0);
        // Rotate around the toe so the heel lifts without sliding the forefoot.
        const FVector Toe(18, 0, 0);
        const FVector Sole = Plant + Rest.RotateVector(Toe) - Boot.RotateVector(Toe);
        const FVector Ankle = Sole + Boot.RotateVector(FVector(0, 0, 8));
        const FVector Socket = Hip + HipRotation.RotateVector(FVector(0, Sign * 9, 0));
        const FVector Knee = Joint(Socket, Ankle, FVector(1, Sign * (.45f - .38f * Pivot), 0), 43, 42);
        Link(LeadThigh + Offset, Socket, Knee, 43);
        Link(LeadShin + Offset, Knee, Ankle, 42);
        Parts[LeadBoot + Offset]->SetRelativeLocationAndRotation(Sole, Boot);

        const FVector Arm = Shoulder + RibRotation.RotateVector(FVector(0, Sign * 19, 0));
        const FVector& Glove = Side == 0 ? LeadHand : RearHand;
        const bool bPunchingArm = (Side == 1) == IsRearPunch(Punch);
        const float Flare = bPunchingArm ? Hook : 0.f;
        const FVector Pole(-.16f, Sign * (.32f + Flare), -1 + .94f * Flare);
        const FVector Elbow = Joint(Arm, Glove, Pole, 31, 36);
        Link(LeadUpperArm + Offset, Arm, Elbow, 31);
        Link(LeadForearm + Offset, Elbow, Glove, 36);
        Parts[LeadMitt + Offset]->SetRelativeLocationAndRotation(Glove,
            FRotationMatrix::MakeFromZY(Glove - Elbow, FVector::RightVector).ToQuat());
    }
}
