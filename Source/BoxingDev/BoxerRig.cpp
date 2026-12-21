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

// Continuous fabric from shoulder to wrap and from hip to boot. The denser
// rings around the joints keep the outside of each fold round in a tight guard.
const FContours& Sleeve()
{
    static const FContours Fit = []
    {
        FContours Cloth;
        Cloth.Loft({{-7,2,2}, {-5,7,7}, {0,9.4f,9.4f}, {6,9.6f,9.6f},
            {14,8.5f,8.5f}, {20,7.5f,7.5f}, {23,8,8}, {25,7,7}, {28,7.3f,7.3f},
            {31,7,7}, {34,7.2f,7.2f}, {38,7.6f,7.6f}, {44,7,7}, {48,6.2f,6.2f},
            {50,6.6f,6.6f}, {52,5,5}, {54,4.7f,4.7f}});
        return Cloth;
    }();
    return Fit;
}

const FContours& Joggers()
{
    static const FContours Fit = []
    {
        FContours Cloth;
        Cloth.Loft({{-6,7,7}, {1,12,11}, {10,12.5f,11}, {20,11.4f,10.2f},
            {30,9.4f,9.1f}, {34,9.6f,9.2f}, {37,8,8}, {40,8.7f,8.7f}, {43,8.3f,8.3f},
            {46,8,8}, {49,8.6f,8.6f}, {56,8.4f,8.4f}, {66,7.1f,7.1f},
            {70,6.4f,6.4f}, {72,7,7}, {75,5.8f,5.8f}, {78,5.3f,5.3f}});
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

    auto* Fleece = Paint(FLinearColor(.028f, .078f, .17f));
    auto* Pants = Paint(FLinearColor(.036f, .047f, .076f));
    FContours Shape;
    Shape.Loft({{-10,9,14}, {-6,14,18,-2}, {2,15,19,-2}, {10,13,17}});
    Shape.Finish(Parts[Trunks], Pants);
    Shape.Loft({{4,15,19,-1}, {5,15.5f,19.5f,-1}, {10,15,19}, {11,14,18}});
    Shape.Finish(Parts[Trunks], Belt);

    // Pullover with a ribbed hem, dropped shoulders and folded hood.
    Shape.Loft({{9,14,18}, {12,14.4f,18.3f}, {15,16,19,-1}, {18,15,18},
                {21,15.4f,18.3f}, {25,14,18}, {35,15,21}, {42,15,23},
                {46,13,22,-1}, {50,10,16,-1}, {53,7,9}});
    Shape.Oval(FVector(-13,0,40), 6,16,12);
    Shape.Oval(FVector(-8,0,49), 9,17,6);
    for (float Sign : {-1.f, 1.f})
    {
        Shape.Oval(FVector(0,Sign*17,42), 10,10,9);
        Shape.Oval(FVector(1,Sign*10,49), 10,6,5);
    }
    Shape.Finish(Parts[Chest], Fleece);
    for (float Sign : {-1.f, 1.f})
    {
        Shape.Loft({{35 + Sign*2,.45f,.45f,15}, {42,.45f,.45f,15},
                    {47,.5f,.5f,12}, {51,.5f,.5f,8}}, FVector(0,Sign*3,0));
    }
    // Repeat the three canvas strokes as a small chest badge.
    for (int32 I = -1; I <= 1; ++I)
    {
        Shape.Loft({{36,.6f,.56f,-.5f}, {40,.6f,.56f,.5f}}, FVector(13 - I, -10 - I*2, 0));
    }
    Shape.Finish(Parts[Chest], Ivory);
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
        Joggers().CreateSection(Parts[LeadThigh + Offset], Pants);
        Shape.Loft({{31,6.2f,6.2f}, {35,5.8f,5.8f}, {43,5,5}});
        Shape.Finish(Parts[LeadShin + Offset], Leather);
        Shape.Loft({{33,6.3f,6.3f}, {35.5f,6,6}});
        Shape.Finish(Parts[LeadShin + Offset], Ivory);
        Shape.Loft({{1,13,5.5f,5}, {4,13.5f,6,5}, {7,12,5.7f,4}, {10,7,5}, {15,5,5}});
        Shape.Finish(Parts[LeadBoot + Offset], Leather);
        Shape.Loft({{0,13.2f,5.7f,5}, {2,13.7f,6.1f,5}});
        for (float Height : {7.f, 9.f, 11.f})
        {
            Shape.Oval(FVector(15 - Height * .82f, 0, Height), 1.3f, 4, .5f);
        }
        Shape.Finish(Parts[LeadBoot + Offset], Ivory);

        Sleeve().CreateSection(Parts[LeadUpperArm + Offset], Fleece);
        Shape.Loft({{19,5.8f,5.8f}, {23,5.6f,5.6f}, {27,5,5}});
        Shape.Finish(Parts[LeadForearm + Offset], Leather);
        Shape.Loft({{-15,5.8f,5.8f}, {-14,6.4f,6.4f}, {-9,6.4f,6.4f}, {-7,6,6}});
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
    Tint(CastChecked<UMaterialInstanceDynamic>(Parts[Chest]->GetMaterial(0)),
         FLinearColor(.62f, .56f, .45f));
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
                     float Dip, float Windup, float Impact, bool bBodyImpact)
{
    const bool bRear = IsRearPunch(Punch);
    const float Mirror = bSouthpaw ? -1.f : 1.f;
    const float Stance = Mirror * (2 * SwitchBlend() - 1);
    const float Hook = IsHookPunch(Punch) ? Extension : 0.f;
    const float Upper = IsUppercutPunch(Punch) ? Extension : 0.f;
    const float Fold = bBodyImpact ? Impact : 0.f;
    const float Sway = 1.2f * FMath::Sin(Breath);
    // Pivot first, transfer weight through the pelvis, then bring the shoulder through.
    const float Push = 1.f - FMath::Square(1.f - Extension);
    const float Turn = FMath::Lerp(Extension, Push, .42f);
    const float RearDrive = bRear ? Push : 0.f;
    const float Direction = bRear ? -Mirror : Mirror;
    const float HipTurn = (bRear ? 35.f : 11.f) * Push + 13 * Hook - 11 * Windup;
    const float ChestTurn = (bRear ? 60.f : 32.f) * Turn + 11 * Hook - 16 * Windup;
    const float Shift = MovingFoot == INDEX_NONE ? 0.f : (MovingFoot == 0 ? 1.f : -1.f) * Lift;
    const FVector Hip((bRear ? 6 : 4) * Push - 2 * Windup, 3 * Shift - Mirror * 3 * RearDrive,
                      84 - 2 * Lift + RearDrive - Dip * .8f - 2 * Windup);
    const FVector Shoulder = Body.TransformPosition(FVector(
        6 + (bRear ? 9 : 5) * Turn + 3 * Upper - 3 * Windup, 2 * Shift - Mirror * 2 * RearDrive,
        29 + Sway - Lift + 3 * RearDrive + 3 * Upper - 5 * Fold - 2 * Windup));
    const FVector Spine = (Shoulder - Hip).GetSafeNormal();
    const FQuat Twist(FVector::UpVector, FMath::DegreesToRadians(18 * Stance + Direction * ChestTurn));
    const FQuat RibRotation = FQuat::FindBetweenNormals(FVector::UpVector, Spine) * Twist;
    const FRotator HipRotation(0, 10 * Stance + Direction * HipTurn, 0);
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
        FRotator(-12 - 4 * Turn + Impact * 15 - Fold * 26, -5 * Stance, 0).Quaternion());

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
        FitCloth(Parts[LeadThigh + Offset], Joggers(), Socket, Knee, Ankle, 43, 42);
        Link(LeadShin + Offset, Knee, Ankle, 42);
        Parts[LeadBoot + Offset]->SetRelativeLocationAndRotation(Sole, Boot);

        const FVector Arm = Shoulder + RibRotation.RotateVector(FVector(0, Sign * 19, 0));
        const FVector& Glove = bRearSide ? RearHand : LeadHand;
        const bool bPunchingArm = bRearSide == bRear;
        const float Flare = bPunchingArm && IsHookPunch(Punch) ? Push : 0.f;
        const float Tuck = bPunchingArm ? Upper : 0.f;
        const FVector Pole(-.16f - .45f * Tuck, Sign * (.32f + Flare - .19f * Tuck), -1 + .94f * Flare);
        const FVector Elbow = Joint(Arm, Glove, Pole, 31, 36);
        FitCloth(Parts[LeadUpperArm + Offset], Sleeve(), Arm, Elbow, Glove, 31, 36);
        Link(LeadForearm + Offset, Elbow, Glove, 36);
        const FQuat Wrist = FRotationMatrix::MakeFromZY(Glove - Elbow, FVector::RightVector).ToQuat();
        const float Roll = bPunchingArm ? Sign * (IsUppercutPunch(Punch) ? -48.f : 65.f) * Extension : 0.f;
        Parts[LeadMitt + Offset]->SetRelativeLocationAndRotation(Glove,
            Wrist * FQuat(FVector::UpVector, FMath::DegreesToRadians(Roll)));
    }
}
