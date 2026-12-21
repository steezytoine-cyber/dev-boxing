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
        Cloth.Crease(.35);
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
        Cloth.Crease(.42);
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
    Shape.Crease(.5);
    // Folded hood tapers into the back rather than floating above the neck.
    Shape.Loft({{28,1,3,-14}, {34,4,10,-14}, {42,6,15,-13},
                {46,7,16,-11}, {50,6,14,-9}, {53,4,10,-7}});
    Shape.Oval(FVector(-8,0,49), 9,17,6);
    for (float Sign : {-1.f, 1.f})
    {
        Shape.Oval(FVector(0,Sign*17,42), 10,10,9);
        Shape.Oval(FVector(1,Sign*10,49), 10,6,5);
    }
    Shape.Finish(Parts[Chest], Fleece);
    // Double welt on the hem and a contrasting hood lining.
    Shape.Loft({{10,14.4f,18.4f}, {11.5f,14.6f,18.6f}});
    Shape.Loft({{47,7,16,-11}, {48.5f,7,15,-10}, {50,5,13,-9}});
    Shape.Finish(Parts[Chest], Binding);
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

    BuildProfile(false);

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
        // Bound leather cuff, contrasting wrist patch and rolled palm.
        Shape.Loft({{-16,5.6f,5.6f}, {-15,6.6f,6.6f}, {-8,6.6f,6.6f}, {-7,6,6}});
        Shape.Oval(FVector(-3,-Sign*3,-2), 4,5,5);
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

void UBoxerRig::BuildProfile(bool bBeard)
{
    auto* Mesh = Parts[Face].Get();
    Mesh->ClearAllMeshSections();
    auto* Base = LoadObject<UMaterialInterface>(nullptr, TEXT("/Engine/BasicShapes/BasicShapeMaterial.BasicShapeMaterial"));
    auto* Hair = UMaterialInstanceDynamic::Create(Base, this);
    auto* Shadow = UMaterialInstanceDynamic::Create(Base, this);
    auto* Eyes = UMaterialInstanceDynamic::Create(Base, this);
    Tint(Hair, bBeard ? FLinearColor(.039f,.018f,.012f) : FLinearColor(.009f,.006f,.006f));
    Tint(Shadow, bBeard ? FLinearColor(.24f,.08f,.042f) : FLinearColor(.11f,.032f,.018f));
    Tint(Eyes, FLinearColor(.57f,.46f,.35f));

    FContours Shape;
    const float Jaw = bBeard ? 7.5f : 6.7f;
    Shape.Loft({{-12,2.4f,3,6}, {-11,4.5f,5,4}, {-9,6.7f,Jaw,2},
        {-5,8,8,1}, {-2,9.3f,8.5f}, {1,9.5f,8.4f,-.2f}, {3,10,8.6f,-.5f},
        {6,9.5f,8,-1}, {9,8,7.3f,-1}, {11,6,5,-1}, {12,2,2,-1}});
    Shape.Loft({{-4.2f,1,1.6f,10}, {-3,1.8f,1.9f,10.3f}, {1,1.1f,1,9.5f}, {3,.7f,.6f,9}});
    for (float Sign : {-1.f,1.f})
    {
        Shape.Oval(FVector(-1,Sign*8.2,-1.4), 1.75f,1.35f,3.1f);
        Shape.Oval(FVector(6.4,Sign*4.3,-2), 2.4f,2.7f,2.2f);
        Shape.Oval(FVector(7.8,Sign*3.6,1.8), 1.85f,3,1);
    }
    Shape.Finish(Mesh, Skin);
    for (float Sign : {-1.f,1.f})
    {
        Shape.Oval(FVector(-.7,Sign*9.35,-1.2), .93f,.35f,1.8f);
        Shape.Oval(FVector(8.5,Sign*3.6,.15), 1,2.3f,.95f);
        Shape.Oval(FVector(10.9,Sign*1.2,-3.9), .7f,.55f,.35f);
    }
    Shape.Oval(FVector(9,0,-6.4), .8f,3,.68f);
    Shape.Finish(Mesh, Shadow);
    for (float Sign : {-1.f,1.f})
    {
        Shape.Oval(FVector(8.85,Sign*3.5,.1), .8f,1.7f,.55f);
    }
    Shape.Finish(Mesh, Eyes);
    for (float Sign : {-1.f,1.f})
    {
        Shape.Oval(FVector(8.5,Sign*3.6,1.6), 1.3f,2.55f,.54f);
        Shape.Oval(FVector(9.5,Sign*3.2,.1), .48f,.73f,.57f);
        Shape.Oval(FVector(1.6,Sign*8.2,2), 1.5f,.7f,3.7f);
    }
    Shape.Oval(FVector(9.6,0,-6.4), .38f,2.7f,.23f);
    Shape.Loft({{-5,3.8f,4,-5}, {-1,5.8f,8,-4}, {3,7.8f,8.8f,-2.7f},
        {6,9.9f,8.6f,-1}, {9,9.1f,7.9f,-1}, {12,6,6,-1}, {13,2,2,-1}});
    if (bBeard)
    {
        // Swept ridges and a short beard framing the jaw.
        for (int32 I = -3; I <= 3; ++I)
        {
            Shape.Oval(FVector(-.4, I * 1.9, 11 - I*I*.33), 8.3f,2.1f,3.3f);
        }
        Shape.Loft({{-14,2,3,5}, {-12,5.3f,6,4}, {-9,7.7f,8,2}, {-7,7,7.7f,2}});
        Shape.Oval(FVector(9,0,-5.3), 1.1f,3.7f,.8f);
        for (float Sign : {-1.f,1.f})
        {
            Shape.Oval(FVector(2,Sign*7.3,-5), 3,1.4f,5.4f);
            Shape.Oval(FVector(6,Sign*5.5,-7.5), 2.3f,1.7f,3.1f);
        }
    }
    else
    {
        // Staggered rows break up the outline of the short curls.
        for (int32 Row = 0; Row < 3; ++Row)
        {
            const int32 Count = 19 - 5 * Row;
            for (int32 I = 0; I < Count; ++I)
            {
                const float Angle = (I + .33f * Row) * 2.f * PI / Count;
                const float R = 2.3f + .38f * FMath::Sin(I * 5.f + Row);
                Shape.Oval(FVector(-1 + (8.5-Row*3) * FMath::Cos(Angle),
                    (7.2-Row*2.5) * FMath::Sin(Angle), 8.5+Row*2.6+.48*FMath::Cos(3*Angle)),
                    R,R,R*1.2f);
            }
        }
    }
    Shape.Finish(Mesh, Hair);
}

void UBoxerRig::SetRedCorner()
{
    bRedCorner = true;
    Bones.Reference = FReferenceSkeleton();
    BuildProfile(true);
    Tint(Kit, FLinearColor(.64f, .019f, .012f));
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
    Parts[Chest]->SetRelativeTransform(FTransform(RibRotation, Hip,
        FVector(bRedCorner ? 1.03 : .96, bRedCorner ? 1.08 : .96, (Shoulder-Hip).Size()/43.)));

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
    Fit(Neck, B::Neck, (Head - Shoulder).Size(), 24);
    Parts[Face]->SetRelativeTransform(Bones.Pose[B::Head]);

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
        FitCloth(Parts[LeadUpperArm + Offset], Sleeve(), Arm, Elbow, Glove, 31, 36);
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
}
