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

    // Closed cross-sections with shared vertices and normals. Sample the
    // profile more densely around the eyes, nose, lips and hairline.
    template<typename FSurface>
    void Sculpt(int32 Rows, int32 Columns, FSurface PointAt)
    {
        const int32 Base = Points.Num();
        for (int32 Row = 0; Row < Rows; ++Row)
        {
            for (int32 Col = 0; Col < Columns; ++Col)
            {
                Points.Add(PointAt(Row, 2. * UE_DOUBLE_PI * Col / Columns));
            }
        }
        for (int32 Row = 0; Row < Rows; ++Row)
        {
            const int32 First = Base + Row * Columns;
            for (int32 Col = 0; Col < Columns; ++Col)
            {
                const int32 A = First + Col;
                const int32 B = First + (Col+1) % Columns;
                const FVector Around = Points[B] - Points[First + (Col+Columns-1) % Columns];
                const FVector Along = Points[Row+1 < Rows ? A+Columns : A] - Points[Row ? A-Columns : A];
                Normals.Add(FVector::CrossProduct(Around, Along).GetSafeNormal());
                if (Row+1 < Rows)
                {
                    Indices.Append({A, A+Columns, B, B, A+Columns, B+Columns});
                }
            }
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

// The torso has two sixteen-vertex armholes. Each sleeve or exposed arm
// shares the exact moving boundary, including through shoulder protraction.
constexpr int32 Underarm = 6;
constexpr int32 ShoulderTop = Underarm + 4;
const FContours& Torso()
{
    static const FContours Fit = []
    {
        FContours Form;
        Form.Loft({{6,12,15}, {9,12.6f,15.5f}, {12,12.9f,15.9f}, {16,12.2f,15},
            {20,12.5f,15.8f}, {25,12.7f,17}, {30,13.3f,18.6f}, {35,14,19.6f},
            {40,14.6f,20.2f}, {45,12.3f,20,-1}, {50,10,16.5f,-1},
            {52,8,11,-.5f}, {53,7.1f,7.4f}});
        for (FVector& P : Form.Points)
        {
            const double Chest = FMath::Exp(-FMath::Square((P.Z-38.)/6.));
            const double Pec = FMath::Exp(-FMath::Square((FMath::Abs(P.Y)-7.5)/6.2));
            P.X += P.X > 0 ? Chest * Pec * 2.4 : -Chest * 1.1;
        }
        Form.Crease(.23);
        for (int32 Row = ShoulderTop-1; Row >= Underarm; --Row)
        {
            for (int32 First : {10,2})
            {
                Form.Indices.RemoveAt((Row * Segments + First) * 6, 4*6, EAllowShrinking::No);
            }
        }
        return Form;
    }();
    return Fit;
}

int32 SeamVertex(int32 Side, int32 I)
{
    const int32 Center = Side == 0 ? 12 : 4;
    // Starting on top, follow the rectangular opening around the rib cage.
    const int32 Row = Underarm + FMath::Clamp(FMath::Abs(I-8)-2, 0, 4);
    const int32 Col = Center + (I < 8 ? -1 : 1) * FMath::Min(2, FMath::Min(I%8, 8-I%8));
    return Row * Segments + Col;
}

const FContours& ArmForm()
{
    static const FContours Fit = []
    {
        FContours Form;
        Form.Loft({{0,8,8}, {2,9.4f,9.2f}, {5,9.6f,9.3f}, {9,8.9f,8.5f},
            {12,7.9f,7.7f}, {16,7.7f,7.1f}, {19,7.6f,6.9f}, {23,6.5f,6.2f},
            {26,5.6f,5.5f}, {29,5.1f,5.1f}, {31,5.2f,5.1f}, {33,5,5},
            {36,5.9f,5.7f}, {39,6.1f,5.6f}, {43,5.6f,5.2f}, {47,4.7f,4.6f},
            {51,4.1f,4.2f}, {54,3.9f,4}});
        // An open seam, with no cap across the armpit.
        Form.Indices.SetNum((Form.Points.Num() - Segments) * 6);
        return Form;
    }();
    return Fit;
}

void ShapeArm(UProceduralMeshComponent* Part, int32 Side, const FTransform& ChestFrame,
              const FVector& Shoulder, const FVector& Elbow, const FVector& Glove, bool bSleeve)
{
    const FVector Out = ChestFrame.GetRotation().GetAxisY() * (Side == 0 ? -1. : 1.);
    const FVector Up = ChestFrame.GetRotation().GetAxisZ();
    const FVector Humerus = (Elbow - Shoulder).GetSafeNormal();
    const FVector Forearm = (Glove - Elbow).GetSafeNormal();
    const FVector Flex = FVector::VectorPlaneProject(Forearm,Humerus);
    const FQuat Collar = FRotationMatrix::MakeFromZX(Out, Up).ToQuat();
    const FQuat Upper = FQuat::FindBetweenNormals(Out, Humerus) * Collar;
    const FQuat Lower = FQuat::FindBetweenNormals(Humerus, Forearm) * Upper;
    const FContours& Form = ArmForm();
    TArray<FVector> Pos, Normal;
    Pos.SetNumUninitialized(Form.Points.Num());
    Normal.SetNumUninitialized(Form.Points.Num());
    for (int32 Row = 0; Row < Pos.Num(); Row += Segments)
    {
        const double D = Form.Points[Row].Z;
        FVector Axis = D <= 31 ? FMath::Lerp(Shoulder,Elbow,D/31.) :
            FMath::Lerp(Elbow,Glove,(D-31.)/36.);
        // A rounded elbow crease on the skin, independent of the joint used by IK.
        // Match the straight sections in both position and slope at their ends.
        if (D > 25. && D < 37.)
        {
            const double T = (D-25.)/12.;
            Axis = Elbow + (Shoulder-Elbow) * (6./31. * (1.-T)*(1.-T))
                + (Glove-Elbow) * (6./36. * T*T);
        }
        const FQuat Rotation = D < 12 ? FQuat::Slerp(Collar, Upper, .35+.65*FMath::SmoothStep(0.,12.,D)) :
            FQuat::Slerp(Upper,Lower,FMath::SmoothStep(22.,40.,D));
        const double Cap = 1. - FMath::SmoothStep(2.,13.,D);
        const double Bulge = FMath::Exp(-FMath::Square((D-17.)/5.));
        for (int32 I = 0; I < Segments; ++I)
        {
            const int32 J = Row + I;
            if (Row == 0)
            {
                Pos[J] = ChestFrame.TransformPosition(Torso().Points[SeamVertex(Side,I)]);
                continue;
            }
            const auto& V = Form.Points[J];
            const double Fabric = bSleeve ? 1.105 + .044*FMath::Sin(.65*D + .8*I) : 1.;
            FVector P = Axis + Rotation.RotateVector(FVector(V.X,V.Y,0) * Fabric);
            P += Out * (3.2 * Cap);
            P += Up * (1.6 * Cap * FMath::Max(0., V.X/9.6));
            const double Curl = FMath::Max(0., FVector::DotProduct(P-Axis,Flex)/7.5);
            P += Flex * (Bulge * (.55 + 1.4*Curl));
            Pos[J] = P;
        }
    }
    // Relax two rows each side of the deltoid cap. Keep the stitched edge fixed.
    for (int32 J = Segments; J < 5*Segments; ++J)
    {
        Normal[J] = Pos[J]*.5 + (Pos[J-Segments]+Pos[J+Segments])*.25;
    }
    for (int32 J = Segments; J < 5*Segments; ++J)
    {
        Pos[J] = Normal[J];
    }
    for (int32 J = 0; J < Pos.Num(); ++J)
    {
        const int32 First = J - J%Segments;
        const FVector Across = Pos[First + (J+1)%Segments] - Pos[First + (J+Segments-1)%Segments];
        const FVector Along = Pos[J+Segments < Pos.Num() ? J+Segments : J] - Pos[J < Segments ? J : J-Segments];
        Normal[J] = FVector::CrossProduct(Across,Along).GetSafeNormal();
        if (J < Segments)
        {
            Normal[J] = ChestFrame.GetRotation().RotateVector(Torso().Normals[SeamVertex(Side,J)]);
        }
    }
    Part->UpdateMeshSection(0,Pos,Normal,{},{},{});
}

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

    auto* Fleece = Paint(FLinearColor(.011f, .032f, .071f));
    auto* Pants = Paint(FLinearColor(.029f, .038f, .058f));
    // Brushed cotton, skin and leather scatter highlights differently.
    Fleece->SetScalarParameterValue(TEXT("Roughness"), .93f);
    Pants->SetScalarParameterValue(TEXT("Roughness"), .89f);
    Skin->SetScalarParameterValue(TEXT("Roughness"), .61f);
    Kit->SetScalarParameterValue(TEXT("Roughness"), .36f);
    Leather->SetScalarParameterValue(TEXT("Roughness"), .49f);
    Binding->SetScalarParameterValue(TEXT("Roughness"), .76f);
    FContours Shape;
    Shape.Loft({{-9,8,13}, {-6,13,17,-2}, {0,14,18,-2}, {7,12,16,-1}});
    Shape.Finish(Parts[Trunks], Pants);
    Shape.Loft({{3,14,18,-1}, {4,14.4f,18.3f,-1}, {8,13,16}, {9,12.5f,15.8f}});
    Shape.Finish(Parts[Trunks], Belt);

    Torso().CreateSection(Parts[Chest], Fleece);
    // Athletic top with a low collar and double hem. The shoulder edges
    // attach to each arm in ShapeArm instead of overlapping shoulder spheres.
    Shape.Loft({{8.5f,12.9f,16}, {10,13.1f,16.1f}});
    Shape.Loft({{51.7f,9.1f,12,-.5f}, {53,7.8f,8.2f}, {54,7.4f,7.7f}});
    Shape.Finish(Parts[Chest], Binding);
    for (int32 I = -1; I <= 1; ++I)
    {
        Shape.Loft({{36,.65f,.58f,-.5f}, {40,.65f,.58f,.5f}}, FVector(14 - I, -9 - I*2, 0));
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

        ArmForm().CreateSection(Parts[LeadUpperArm + Offset], Skin);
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
    Hair->SetScalarParameterValue(TEXT("Roughness"), .88f);
    Shadow->SetScalarParameterValue(TEXT("Roughness"), .73f);
    const FSlice Skull[] = {
        {-11.9f,.2f,.2f,7}, {-11.45f,2.45f,3.2f,6.1f}, {-10.2f,4.9f,5.2f,4.3f},
        {-9,6.2f,6.1f,2.8f}, {-8,7.3f,6.6f,1.45f}, {-7.3f,7.9f,6.8f,1.25f},
        {-6.65f,8.3f,7,1}, {-6.2f,8.35f,7.15f,.85f}, {-5.6f,8.7f,7.2f,.8f},
        {-4.6f,9,7.45f,.35f}, {-4,9.35f,7.7f,0}, {-3.55f,9.5f,7.9f,-.1f},
        {-2.9f,9.7f,8.1f,-.3f}, {-2.2f,9.8f,8.2f,-.4f}, {-1.2f,9.9f,8.2f,-.6f},
        {-.6f,9.95f,8.2f,-.65f}, {0,10,8.1f,-.7f}, {.8f,10,8.05f,-.6f},
        {1.7f,10.2f,8.1f,-.65f}, {2.35f,10.25f,8.25f,-.75f}, {3.3f,10.2f,8.4f,-.9f},
        {5.5f,9.9f,8.4f,-1}, {7.5f,9.25f,8,-1.2f}, {9,8,7,-1.35f},
        {10.5f,6,5.5f,-1.5f}, {11.6f,3.7f,3.3f,-1.5f}, {12,.1f,.1f,-1.5f}
    };
    auto Curve = [](double D) { return FMath::Exp(-D*D); };
    auto SkullPoint = [&](int32 Row, double A)
    {
        const FSlice& R = Skull[Row];
        const double X = FMath::Cos(A), Y = FMath::Sin(A), Z = R.Height;
        const double W = R.Width + (bBeard ? .83 : -.12) * Curve((Z+8)/3.5);
        const double Side = FMath::Abs(W * Y);
        const double Front = FMath::SmoothStep(.15, .9, X);
        const double Nose = (bBeard ? 2.9 : 2.45) * Curve((Z+2.85)/1.26) * Curve(Side/1.29)
            + 1.53 * Curve((Z+.55)/2.6) * Curve(Side/.93)
            + 1.3 * Curve((Z+3.38)/.72) * Curve((Side-1.34)/.75);
        const double Brow = .87 * Curve((Z-1.62-.13*Side)/.87) * Curve((Side-3.6)/2.7);
        const double Socket = .57 * Curve((Z-.16)/.86) * Curve((Side-3.6)/2.);
        const double Cheek = 1.02 * Curve((Z+1.8)/1.84) * Curve((Side-4.5)/2.2);
        const double Mouth = .68 * Curve((Z+6.2)/1.5) * Curve(Side/3.);
        const double Chin = (bBeard ? 1.1 : .52) * Curve((Z+10)/1.35) * Curve(Side/3.8);
        // Round the back of the skull into the neck while keeping the chin forward.
        const double Nape = 2.1 * Curve((Z+5.5)/3.3) * FMath::SmoothStep(.0,.96,-X);
        return FVector(R.Forward + R.Depth*X - Nape + Front * (Nose+Brow-Socket+Cheek+Mouth+Chin), W*Y, Z);
    };
    Shape.Sculpt(UE_ARRAY_COUNT(Skull), 64, SkullPoint);
    for (double Side : {-1.,1.})
    {
        Shape.Oval(FVector(-1.3,Side*8.16,-1.35), 1.54f,1.06f,2.85f);
    }
    Shape.Finish(Mesh, Skin);
    for (double Side : {-1.,1.})
    {
        Shape.Oval(FVector(-1.22,Side*9.05,-1.35), .78f,.24f,1.68f);
        Shape.Oval(FVector(10.45,Side*1.12,-3.78), .59f,.45f,.24f);
        Shape.Oval(FVector(8.06,Side*3.55,.10), .74f,1.95f,.79f);
    }
    Shape.Oval(FVector(9.69,0,-6.27), .47f,2.65f,.52f);
    Shape.Finish(Mesh, Shadow);
    for (double Side : {-1.,1.})
    {
        Shape.Oval(FVector(8.35,Side*3.48,.17), .59f,1.52f,.45f);
    }
    Shape.Finish(Mesh, Eyes);
    for (double Side : {-1.,1.})
    {
        Shape.Oval(FVector(8.8,Side*3.28,.19), .35f,.62f,.5f);
        Shape.Sculpt(9, 8, [&](int32 Row, double A)
        {
            const double T = Row / 8.;
            const double Width = .18 + .34 * FMath::Sin(PI*T);
            return FVector(10.25-2.62*T*T + Width*FMath::Cos(A), Side*(1.22 + 4.61*T),
                1.41 + .8*FMath::Sin(2.3*T) + Side*Width*FMath::Sin(A));
        });
    }
    Shape.Oval(FVector(10.03,0,-6.25), .19f,2.48f,.17f);
    // Hair follows the skull from the nape to the temples. Vary the wave
    // direction across the crown so the silhouette reads at ringside.
    Shape.Sculpt(29, 80, [&](int32 Row, double A)
    {
        const double T = Row/28., X = FMath::Cos(A), Y = FMath::Sin(A);
        const double Line = -5.6 + 8.1*FMath::SmoothStep(-.9,-.08,X)
            + 3.8*FMath::SmoothStep(.28,.72,X) - 2.9*Curve((X-.23)/.105);
        const double Z = FMath::Lerp(Line,12.,FMath::Sin(T*UE_DOUBLE_PI*.5));
        int32 Hi = 1;
        while (Hi < int32(UE_ARRAY_COUNT(Skull))-1 && Skull[Hi].Height < Z) { ++Hi; }
        const double U = (Z-Skull[Hi-1].Height)/(Skull[Hi].Height-Skull[Hi-1].Height);
        // The first row disappears inside the scalp, even behind the ear.
        FVector P = FMath::Lerp(SkullPoint(Hi-1,A), SkullPoint(Hi,A), U);
        const double Crown = FMath::SmoothStep(bBeard ? 4. : 5.8,10.6,Z);
        const double Fade = FMath::SmoothStep(0.,.09,T);
        const double Wave = bBeard ? .32*FMath::Sin(18*A+T*11) :
            .56*FMath::Sin(24*A+T*8)*FMath::Cos(38*T+3*A) + .32*FMath::Sin(13*A-19*T);
        const double Fringe = 1.-FMath::SmoothStep(.65,1.,T);
        const double Radius = (-.18 + Fade*(.45+Crown*(1.1+Wave))) * Fringe;
        P += FVector(X*Radius, Y*Radius, Crown*Fade*((bBeard ? 2. : 2.9) +
            Fringe*(Wave + (bBeard ? 2.2*X : .15))));
        if (bBeard) { P.X -= 1.4*Crown; }
        return P;
    });
    if (bBeard)
    {
        // A jaw-following beard, tapered into the sideburns.
        Shape.Sculpt(10, 64, [&](int32 Row, double A)
        {
            const double X = FMath::Cos(A);
            FVector Point = SkullPoint(Row,A);
            const double Edge = -7.55 + 7.*Curve((X-.25)/.32);
            const double Thickness = .8 * FMath::SmoothStep(-.55,.16,X) *
                (1. - FMath::SmoothStep(Edge-1.5,Edge, Point.Z));
            Point += FVector(X,FMath::Sin(A), -.9)*(Thickness-.08);
            return Point;
        });
        Shape.Oval(FVector(9.62,0,-5.46), .65f,3.56f,.64f);
    }
    Shape.Finish(Mesh, Hair);
}

void UBoxerRig::SetRedCorner()
{
    bRedCorner = true;
    Bones.Reference = FReferenceSkeleton();
    BuildProfile(true);
    // Red corner trains in a contrasting long-sleeved compression top.
    for (int32 Arm : {LeadUpperArm, RearUpperArm})
    {
        Parts[Arm]->SetMaterial(0, Parts[Chest]->GetMaterial(0));
    }
    Tint(Kit, FLinearColor(.52f, .012f, .01f));
    Tint(Skin, FLinearColor(.59f, .30f, .17f));
    Tint(CastChecked<UMaterialInstanceDynamic>(Parts[Chest]->GetMaterial(0)),
         FLinearColor(.385f, .353f, .304f));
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
        ShapeArm(Parts[LeadUpperArm + Offset], Side, Parts[Chest]->GetRelativeTransform(),
                 Arm, Elbow, Glove, bRedCorner);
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
