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
constexpr int32 Segments = 32;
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

    void Lace(const FVector& From, const FVector& To)
    {
        const int32 Start = Points.Num();
        const FVector Axis = To-From;
        const float H = float(Axis.Size());
        const FQuat Rotation = FQuat::FindBetweenNormals(FVector::UpVector,Axis.GetSafeNormal());
        Loft({{0,.16f,.16f}, {.22f,.235f,.235f}, {H,.19f,.19f}});
        for (int32 I = Start; I < Points.Num(); ++I)
        {
            Points[I] = From + Rotation.RotateVector(Points[I]);
            Normals[I] = Rotation.RotateVector(Normals[I]);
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

// Cut both halves from a common half-ellipse at the waistband. The inseam
// stays at the midline until the fabric splits into the two leg openings.
void FitShorts(UProceduralMeshComponent* Part, const FTransform& Pelvis, int32 Side,
               const FVector& Hip, const FVector& Knee, bool bLong)
{
    constexpr int32 Around = 40;
    const double Sign = Side ? 1. : -1.;
    const double Length = bLong ? 31. : 23.;
    const double Rows[] = {-4., -2., 0., 2., 4., 6., 8., 10., 12., 14., 16.,
        16.+(Length-16.)*.30, 16.+(Length-16.)*.61, Length-1.45, Length-.64, Length, Length+.12};
    const FQuat Thigh = FQuat::FindBetweenNormals(FVector::DownVector,(Knee-Hip).GetSafeNormal());
    const bool bCreate = Part->GetNumSections() == 0;
    TArray<FVector> Pos, Norm;
    TArray<int32> Indices[3];
    Pos.Reserve(Around * UE_ARRAY_COUNT(Rows));
    for (int32 Row = 0; Row < int32(UE_ARRAY_COUNT(Rows)); ++Row)
    {
        const double D = Rows[Row];
        const double Blend = FMath::SmoothStep(-1.,15.,D);
        const double Gather = FMath::SmoothStep(-1.,4.,D);
        for (int32 I = 0; I < Around; ++I)
        {
            const double Angle = I*2.*UE_DOUBLE_PI/Around;
            const double X = FMath::Cos(Angle), Y = FMath::Sin(Angle);
            const double Outside = FMath::Max(0.,Y);
            const double SideSlit = 2.35 * FMath::Pow(Outside,18.) * FMath::SmoothStep(16.,Length,D);
            const double Pleat = (.34 * FMath::Sin(8.*Angle+.15*D) + .20 * FMath::Sin(13.*Angle-.22*D))
                * FMath::SmoothStep(-3.,5.,D);
            const FVector Top = Pelvis.TransformPosition(FVector(
                1.+(10.7+Gather+Pleat)*X, Sign*(14.55+1.7*Gather+Pleat)*Outside, -D));
            const double Depth = (bLong ? 11.5 : 10.65) + Pleat;
            const double Width = (bLong ? 10.55 : 9.85) + Pleat;
            const double Edge = Row == int32(UE_ARRAY_COUNT(Rows))-1 ? .938 : 1.;
            const FVector Hem = Hip + (Knee-Hip)*((D-SideSlit)/43.)
                + Thigh.RotateVector(FVector(1.1+Depth*X*Edge, Sign*(Width*Y*Edge-1.),0));
            const double T = Y >= 0 ? Blend : FMath::SmoothStep(7.,15.,D);
            Pos.Add(FMath::Lerp(Top,Hem,T));
            if (bCreate && Row > 0)
            {
                const int32 A = (Row-1)*Around + I, B = (Row-1)*Around + (I+1)%Around;
                const bool bTrim = Row == 15 || I == 8 || I == 11;
                auto& Band = Indices[bTrim ? 1 : I == 9 || I == 10 ? 2 : 0];
                if (Side == 0) Band.Append({A,A+Around,B,B,A+Around,B+Around});
                else Band.Append({A,B,A+Around,B,B+Around,A+Around});
            }
        }
    }
    Norm.Reserve(Pos.Num());
    for (int32 I = 0; I < Pos.Num(); ++I)
    {
        const int32 Start = I-I%Around;
        const FVector Across = Pos[Start+(I+1)%Around]-Pos[Start+(I+Around-1)%Around];
        const FVector Along = Pos[I+Around < Pos.Num()? I+Around : I]-Pos[I<Around? I : I-Around];
        Norm.Add((-Sign*FVector::CrossProduct(Across,Along)).GetSafeNormal());
    }
    for (int32 Section = 0; Section < 3; ++Section)
    {
        if (bCreate) Part->CreateMeshSection(Section,Pos,Indices[Section],Norm,{},{},{},false);
        else Part->UpdateMeshSection(Section,Pos,Norm,{},{},{});
    }
}

// The first ring matches the shoe's instep. Rotate the remaining rings
// progressively towards the shin, including the lacing and both cuff bands.
void FitBoot(UProceduralMeshComponent* Part, const FTransform& Foot, const FVector& Knee)
{
    static const FContours Shaft = []
    {
        FContours Shape;
        Shape.Loft({{7.45f,8.55f,4.6f,1.7f}, {8.8f,7.13f,4.6f,.64f}, {10,6.3f,4.56f,-.04f},
                    {12,5.64f,4.58f,-.33f}, {14.5f,5.32f,4.61f,-.53f},
                    {17,5.44f,4.83f,-.8f}, {20,5.85f,5.2f,-1.21f}, {22,6.15f,5.42f,-1.45f},
                    {23,6.32f,5.54f,-1.57f}, {23.5f,6.27f,5.48f,-1.58f}});
        return Shape;
    }();
    static const FContours Trim = []
    {
        FContours Shape;
        Shape.Loft({{22.42f,6.36f,5.62f,-1.51f}, {23.23f,6.44f,5.68f,-1.57f}});
        Shape.Loft({{20.83f,6.12f,5.45f,-1.30f}, {21.21f,6.19f,5.52f,-1.36f}});
        for (int32 J = 0; J < 5; ++J)
        {
            const double H = 10.4+J*1.88;
            const double Tip = 4.76 + 1.34*FMath::Exp(-.58*J);
            const double Next = 4.76 + 1.34*FMath::Exp(-.58*(J+1));
            for (double Side : {-1.,1.})
            {
                Shape.Lace(FVector(Tip-.31,Side*1.92,H),FVector((Tip+Next)*.5+.14,0,H+.94));
                Shape.Lace(FVector((Tip+Next)*.5+.14,0,H+.94),FVector(Next-.31,-Side*1.92,H+1.88));
            }
        }
        return Shape;
    }();
    const FVector Pivot(0,0,8);
    const FVector Axis = (Foot.InverseTransformPosition(Knee)-Pivot).GetSafeNormal();
    const FQuat Bend = FQuat::FindBetweenNormals(FVector::UpVector,Axis);
    Part->SetRelativeTransform(Foot);
    TArray<FVector> Pos, Norm;
    for (int32 Section = 0; Section < 2; ++Section)
    {
        const FContours& Cut = Section ? Trim : Shaft;
        Pos.Reset(Cut.Points.Num());
        Norm.Reset(Cut.Normals.Num());
        double LastHeight = -1.;
        FQuat Rotation = FQuat::Identity;
        for (int32 I = 0; I < Cut.Points.Num(); ++I)
        {
            const FVector& V = Cut.Points[I];
            if (V.Z != LastHeight)
            {
                LastHeight = V.Z;
                Rotation = FQuat::Slerp(FQuat::Identity,Bend,FMath::SmoothStep(7.45,18.,V.Z));
            }
            Pos.Add(Pivot + Rotation.RotateVector(V-Pivot));
            Norm.Add(Rotation.RotateVector(Cut.Normals[I]));
        }
        if (Section >= Part->GetNumSections())
            Part->CreateMeshSection(Section,Pos,Cut.Indices,Norm,{},{},{},false);
        else
            Part->UpdateMeshSection(Section,Pos,Norm,{},{},{});
    }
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
        nullptr, TEXT("/Game/FighterArt/M_CornerKit.M_CornerKit"));
    if (!Base) Base = LoadObject<UMaterialInterface>(
        nullptr, TEXT("/Engine/BasicShapes/BasicShapeMaterial.BasicShapeMaterial"));
    auto Paint = [this, Base](FLinearColor Color)
    {
        UMaterialInstanceDynamic* Material = UMaterialInstanceDynamic::Create(Base, this);
        Tint(Material, Color);
        return Material;
    };
    Kit = Paint(FLinearColor(.006f, .024f, .108f));
    Belt = Paint(FLinearColor(.62f, .54f, .40f));
    auto* Binding = Paint(FLinearColor(.012f, .017f, .026f));
    auto* Ivory = Paint(FLinearColor(.55f, .49f, .39f));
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

    auto* Pants = Paint(FLinearColor(.012f, .031f, .080f));
    // Give fabric and leather different highlights.
    Pants->SetScalarParameterValue(TEXT("Roughness"), .52f);
    Pants->SetScalarParameterValue(TEXT("Specular"), .24f);
    Kit->SetScalarParameterValue(TEXT("Roughness"), .43f);
    Kit->SetScalarParameterValue(TEXT("Specular"), .28f);
    Leather->SetScalarParameterValue(TEXT("Roughness"), .49f);
    Binding->SetScalarParameterValue(TEXT("Roughness"), .76f);
    FContours Shape;
    // A flat fitted belt with narrow piping, leaving the rear silhouette
    // to the draped panels rather than a rounded solid hip piece.
    Shape.Loft({{1,12.9f,16.65f,1}, {3,13.2f,16.55f,1}, {7.8f,13.1f,15.75f,1}});
    Shape.Finish(Parts[Trunks], Pants);
    Shape.Loft({{1.7f,13.37f,16.9f,1}, {2.45f,13.45f,16.94f,1}});
    Shape.Loft({{7.35f,13.39f,16.15f,1}, {8.1f,13.37f,16.05f,1}});
    Shape.Loft({{2.6f,.7f,4.6f,14.11f}, {7.2f,.7f,4.6f,14.1f}});
    Shape.Finish(Parts[Trunks], Belt);

    BuildProfile(false);
    // Blue uses the textured skin fill. Red switches to the vertex-lit bounce.
    Parts[Chest]->SetLightingChannels(true, false, true);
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
        auto* Shorts = Parts[LeadThigh + Offset].Get();
        Shorts->SetMaterial(0, Pants);
        Shorts->SetMaterial(1, Ivory);
        Shorts->SetMaterial(2, Kit);

        Parts[LeadShin + Offset]->SetMaterial(0, Leather);
        Parts[LeadShin + Offset]->SetMaterial(1, Ivory);
        Shape.Loft({{.9f,13.38f,5.0f,4.7f}, {2.2f,13.45f,5.17f,4.65f}, {3.7f,13.15f,5.08f,4.6f},
                    {4.85f,12.1f,4.89f,4.f}, {5.6f,10.95f,4.7f,3.36f}, {7.45f,8.55f,4.6f,1.7f}});
        Shape.Finish(Parts[LeadBoot + Offset], Leather);
        Shape.Loft({{0,12.95f,5.11f,4.75f}, {.42f,13.54f,5.3f,4.68f}, {1.36f,13.57f,5.31f,4.69f}});
        for (double Edge : {-1.,1.})
        {
            for (int32 J = 0; J < 4; ++J)
            {
                const double X = 12.75-J*2.1;
                Shape.Lace(FVector(X,Edge*2.04,6.06+J*.93),
                           FVector(X-2.1,-Edge*2.04,6.99+J*.93));
            }
        }
        Shape.Lace(FVector(3,Sign*5.03,2.2),FVector(.15,Sign*4.52,7.8));
        Shape.Lace(FVector(5,Sign*5.09,2.2),FVector(2.15,Sign*4.61,7.8));
        Shape.Finish(Parts[LeadBoot + Offset], Ivory);

        Shape.Loft({{19,5.8f,5.8f}, {23,5.6f,5.6f}, {27,5,5}});
        Shape.Finish(Parts[LeadForearm + Offset], Leather);
        // A wrapped wrist, curved palm and bound knuckle seam.
        Shape.Loft({{-16,5.5f,5.3f}, {-15.5f,6.4f,6.2f}, {-14.9f,6.7f,6.4f},
                    {-9,6.6f,6.4f}, {-8,6.5f,6.2f}, {-7,5.9f,5.8f}});
        Shape.Oval(FVector(-2.24,-Sign*1.35,-1), 3.85f,4.9f,6.1f);
        Shape.Loft({{-7.9f,6.1f,6.1f}, {-7.55f,6.3f,6.3f}, {-7.3f,6.2f,6.1f}});
        Shape.Finish(Parts[LeadMitt + Offset], Binding);
        Shape.Loft({{-15.1f,6.79f,6.52f}, {-14.7f,6.81f,6.55f}});
        Shape.Loft({{-9.1f,6.72f,6.51f}, {-8.7f,6.71f,6.5f}});
        for (int32 Mark = -1; Mark <= 1; ++Mark)
        {
            const double X = Mark*1.22;
            Shape.Lace(FVector(X-.55,Sign*6.39,-13.2),FVector(X+.55,Sign*6.39,-10.8));
        }
        Shape.Finish(Parts[LeadMitt + Offset], Ivory);
        Shape.Loft({{-8,5.75f,5.85f}, {-6.9f,6.1f,6.14f,.4f}, {-4,6.72f,7.14f,1.1f},
                    {-.2f,7.9f,8.05f,1.36f}, {3.4f,8.35f,8.23f,1.05f},
                    {5.6f,8.22f,7.95f,.86f}, {7.2f,7.58f,7.43f,.66f},
                    {8.5f,6.28f,6.4f,.48f}, {9.4f,4.18f,4.77f,.54f}, {9.8f,1.85f,2.5f,.69f}});
        Shape.Loft({{-7.6f,1.1f,1.f,-1.f},{-6.3f,2.8f,2.25f,-1.45f},
                    {-3.6f,3.85f,3.31f,-2.34f},{-.4f,3.88f,3.05f,-3.63f},
                    {2.25f,3.11f,2.79f,-4.53f},{4.3f,2.1f,1.74f,-4.4f},{5.1f,.7f,.6f,-4.1f}},
                    FVector(0,-Sign*5.2,0));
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
    Parts[Chest]->SetLightingChannels(true, true, false);
    Bones.Reference = FReferenceSkeleton();
    BuildProfile(true);
    Tint(Kit, FLinearColor(.18f, .007f, .005f));
    Tint(CastChecked<UMaterialInstanceDynamic>(Parts[Trunks]->GetMaterial(0)),
         FLinearColor(.145f, .012f, .019f));
}

void UBoxerRig::SetImpactColor(FLinearColor Color)
{
    Tint(Belt, Color * .66f);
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
        FitShorts(Parts[LeadThigh + Offset], Bones.Pose[B::Pelvis], Side, Socket, Knee, bRedCorner);
        FitBoot(Parts[LeadShin + Offset], Bones.Pose[B::FootL + Limb], Knee);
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
