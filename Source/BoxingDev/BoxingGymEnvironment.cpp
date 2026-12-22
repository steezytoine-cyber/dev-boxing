#include "BoxingGymMode.h"

#include "Components/DirectionalLightComponent.h"
#include "Components/ModelComponent.h"
#include "Components/PointLightComponent.h"
#include "Components/TextRenderComponent.h"
#include "Engine/DirectionalLight.h"
#include "Engine/Level.h"
#include "Engine/World.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "ProceduralMeshComponent.h"

namespace
{
// Batch the fixed gym by finish so every seam, tie and window pane shares a draw call.
struct FGymSurface
{
    TArray<FVector> Points;
    TArray<FVector> Normals;
    TArray<int32> Indices;

    void Face(FVector Center, FVector U, FVector V)
    {
        const int32 N = Points.Num();
        Points.Append({Center-U-V, Center+U-V, Center+U+V, Center-U+V});
        const FVector Normal = FVector::CrossProduct(U, V).GetSafeNormal();
        Normals.Append({Normal, Normal, Normal, Normal});
        Indices.Append({N, N+2, N+1, N, N+3, N+2});
    }

    void Block(FVector Center, FVector Size, float Yaw = 0)
    {
        const FRotator Rotation(0, Yaw, 0);
        const FVector X = Rotation.RotateVector(FVector(Size.X / 2, 0, 0));
        const FVector Y = Rotation.RotateVector(FVector(0, Size.Y / 2, 0));
        const FVector Z(0, 0, Size.Z / 2);
        Face(Center+X, Y, Z);
        Face(Center-X, Z, Y);
        Face(Center+Y, Z, X);
        Face(Center-Y, X, Z);
        Face(Center+Z, X, Y);
        Face(Center-Z, Y, X);
    }

    void Tube(FVector A, FVector B, float Radius)
    {
        constexpr int32 Sides = 24;
        const int32 Base = Points.Num();
        const FVector Axis = (B-A).GetSafeNormal();
        const FMatrix Frame = FRotationMatrix::MakeFromZ(Axis);
        for (int32 I = 0; I < Sides; ++I)
        {
            const double Angle = I * 2. * UE_DOUBLE_PI / Sides;
            const FVector R = Frame.GetUnitAxis(EAxis::X) * FMath::Cos(Angle)
                            + Frame.GetUnitAxis(EAxis::Y) * FMath::Sin(Angle);
            Points.Append({A+R*Radius, B+R*Radius, A+R*Radius, B+R*Radius});
            Normals.Append({R, R, -Axis, Axis});
            const int32 J = Base + 4 * I;
            const int32 K = Base + 4 * ((I+1) % Sides);
            Indices.Append({J, J+1, K, K, J+1, K+1});
            if (I > 0 && I < Sides-1)
            {
                Indices.Append({Base+2, J+2, K+2, Base+3, K+3, J+3});
            }
        }
    }

    void Finish(UProceduralMeshComponent* Gym, UMaterialInterface* Base, FLinearColor Color)
    {
        const int32 Section = Gym->GetNumSections();
        Gym->CreateMeshSection(Section, Points, Indices, Normals, {}, {}, {}, false);
        auto* Material = UMaterialInstanceDynamic::Create(Base, Gym);
        Material->SetVectorParameterValue(TEXT("Color"), Color);
        Gym->SetMaterial(Section, Material);
    }
};
}

void ABoxingGymMode::BuildGym()
{
    UWorld* World = GetWorld();
    // Engine/Maps/Entry contains a solid BSP brush at the origin. Hide it in
    // this play world only. The generated canvas is the gym's ground plane.
    if (World->GetMapName().EndsWith(TEXT("Entry")))
    {
        for (UModelComponent* Brush : World->PersistentLevel->ModelComponents)
        {
            if (Brush)
            {
                Brush->SetVisibility(false);
                Brush->SetHiddenInGame(true);
                Brush->SetCollisionEnabled(ECollisionEnabled::NoCollision);
            }
        }
    }
    AActor* Room = World->SpawnActor<AActor>();
    auto* Gym = NewObject<UProceduralMeshComponent>(Room, TEXT("BoxingClub"));
    Room->SetRootComponent(Gym);
    Gym->SetCollisionEnabled(ECollisionEnabled::NoCollision);
    Gym->SetCanEverAffectNavigation(false);

    FGymSurface Steel, Mat, Paint, White, Red, Blue, Leather, Brass, Wall, Glass;
    Mat.Block({0,0,-4}, {660,660,8});
    Steel.Block({0,0,-35}, {658,658,54});
    Wall.Block({0,0,-67}, {1950,1670,12});
    Wall.Block({0,-660,165}, {1950,20,460});
    Steel.Block({0,-646,0}, {1950,10,122});
    Brass.Block({0,-640,62}, {1950,3,5});

    // A two-line canvas seal with three diagonal strokes inside it.
    for (int32 I = 0; I < 96; ++I)
    {
        const double A = I * 2. * UE_DOUBLE_PI / 96.;
        const FVector Ray(FMath::Cos(A), FMath::Sin(A), 0);
        const float Yaw = FMath::RadiansToDegrees(A);
        Paint.Block(Ray * 98 + FVector(0,0,.10), {3,6.6,.08}, Yaw);
        Paint.Block(Ray * 106 + FVector(0,0,.10), {1,7.1,.08}, Yaw);
    }
    for (int32 I = -1; I <= 1; ++I)
    {
        Paint.Block({I * 21.,0,.1}, {13, I == 0 ? 112. : 82.,.08}, -26);
    }

    for (float Side : {-1.f, 1.f})
    {
        Wall.Block({Side*900,0,165}, {20,1350,460});
        Paint.Block({Side*281,0,.1}, {2,563,.08});
        Paint.Block({0,Side*281,.1}, {560,2,.08});
        for (float End : {-1.f, 1.f})
        {
            auto& Corner = Side < 0 ? Blue : Red;
            const FVector Post(Side * 306, End * 306, 0);
            Steel.Tube(Post, Post + FVector(0,0,151), 6);
            const FVector Pad(Side * 296, End * 296, 0);
            Corner.Tube(Pad + FVector(0,0,25), Pad + FVector(0,0,143), 13);
            for (float Z : {30.f, 137.f})
            {
                White.Tube(Pad + FVector(0,0,Z), Pad + FVector(0,0,Z+3), 13.3f);
            }
        }
        for (int32 Level = 0; Level < 4; ++Level)
        {
            auto& Rope = Level == 3 ? Red : (Level == 0 ? Blue : White);
            const double Z = 44 + 29 * Level;
            Rope.Tube({-306,Side*306,Z}, {306,Side*306,Z}, 2.15f);
            Rope.Tube({Side*306,-306,Z}, {Side*306,306,Z}, 2.15f);
            for (float End : {-1.f, 1.f})
            {
                auto& Corner = End < 0 ? Blue : Red;
                Corner.Tube({End*257,Side*306,Z}, {End*297,Side*306,Z}, 3.8f);
                White.Tube({End*254,Side*306,Z}, {End*259,Side*306,Z}, 4);
            }
        }
        for (float X : {-161.f, 0.f, 161.f})
        {
            Leather.Block({X,Side*306,87.5}, {4,5,92});
            Leather.Block({Side*306,X,87.5}, {5,4,92});
        }

        // Recessed steel-framed windows and a training bay on each side.
        for (float Bay : {240.f, 475.f, 710.f})
        {
            const float X = Side * Bay;
            Steel.Block({X,-641,192}, {197,10,213});
            Glass.Block({X,-635,192}, {180,3,198});
            for (float Offset : {-45.f, 0.f, 45.f})
            {
                Steel.Block({X+Offset,-631,192}, {4,6,200});
                Steel.Block({X,-631,192+Offset}, {182,6,4});
            }
            Steel.Block({X,-626,88}, {205,30,8});
            Steel.Block({X+Side*113,-621,160}, {16,38,440});
        }
        for (double X : {Side * 177., Side * 393.})
        {
            const FVector Bag(X,-470,0);
            Leather.Tube(Bag + FVector(0,0,4), Bag + FVector(0,0,139), 22);
            for (float Z : {7.f, 126.f})
            {
                Red.Tube(Bag+FVector(0,0,Z), Bag+FVector(0,0,Z+8), 22.4f);
                Brass.Tube(Bag+FVector(0,0,Z+8), Bag+FVector(0,0,Z+10), 22.6f);
            }
            for (float Strap : {-1.f, 1.f})
            {
                Steel.Tube(Bag+FVector(18*Strap,0,139), Bag+FVector(0,0,178), 1.5f);
            }
            Steel.Tube(Bag+FVector(0,0,178), Bag+FVector(0,0,287), 1.1f);
        }
        Leather.Block({Side*272,-567,-14}, {158,36,9});
        for (float Leg : {210.f, 334.f})
        {
            Steel.Block({Side*Leg,-567,-39}, {7,32,43});
        }
    }
    Steel.Block({0,-470,291}, {1670,16,16});
    Steel.Block({0,-632,142}, {231,8,61});
    for (float Z : {116.f, 168.f})
    {
        Brass.Block({0,-627,Z}, {216,2,2.5});
    }
    auto* Base = LoadObject<UMaterialInterface>(nullptr, TEXT("/Engine/BasicShapes/BasicShapeMaterial.BasicShapeMaterial"));
    Steel.Finish(Gym, Base, {.022f,.032f,.046f});
    Mat.Finish(Gym, Base, {.030f,.058f,.107f});
    Paint.Finish(Gym, Base, {.085f,.132f,.20f});
    White.Finish(Gym, Base, {.47f,.48f,.46f});
    Red.Finish(Gym, Base, {.23f,.015f,.012f});
    Blue.Finish(Gym, Base, {.012f,.036f,.17f});
    Leather.Finish(Gym, Base, {.065f,.036f,.029f});
    Brass.Finish(Gym, Base, {.73f,.39f,.11f});
    Wall.Finish(Gym, Base, {.016f,.023f,.037f});
    Glass.Finish(Gym, Base, {.043f,.083f,.145f});
    Gym->RegisterComponent();

    auto* Sign = NewObject<UTextRenderComponent>(Room);
    Sign->SetupAttachment(Gym);
    Sign->SetRelativeLocationAndRotation(FVector(0,-624,142), FRotator(0,90,0));
    Sign->SetHorizontalAlignment(EHTA_Center);
    Sign->SetVerticalAlignment(EVRTA_TextCenter);
    Sign->SetText(FText::FromString(TEXT("BOXING CLUB")));
    Sign->SetWorldSize(34);
    Sign->SetXScale(.77f);
    Sign->SetTextRenderColor(FColor(247,216,161));
    Sign->SetCastShadow(false);
    Sign->RegisterComponent();

    // Warm canvas light, cooler rim. Only the key needs a shadow map.
    auto* Key = World->SpawnActor<ADirectionalLight>(FVector::ZeroVector, FRotator(-48,-58,0));
    Key->GetLightComponent()->SetLightColor({1.f,.92f,.84f});
    Key->GetLightComponent()->SetIntensity(3.2f);
    auto* Rim = World->SpawnActor<ADirectionalLight>(FVector::ZeroVector, FRotator(-26,116,0));
    Rim->GetLightComponent()->SetLightColor({.56f,.78f,1.f});
    Rim->GetLightComponent()->SetIntensity(3.3f);
    Rim->GetLightComponent()->SetCastShadows(false);
    // Broad ringside bounce keeps cheek and glove detail in shadow.
    auto* Fill = World->SpawnActor<ADirectionalLight>(FVector::ZeroVector, FRotator(-9,-122,0));
    Fill->GetLightComponent()->SetLightColor({1.f,.91f,.82f});
    Fill->GetLightComponent()->SetIntensity(1.4f);
    Fill->GetLightComponent()->SetCastShadows(false);
    // A low soft fill opposite the key reaches the eye sockets without
    // raising the canvas, glove and shoulder highlights across the ring.
    auto* SkinFill = World->SpawnActor<ADirectionalLight>(FVector::ZeroVector, FRotator(-16,-158,0));
    SkinFill->GetLightComponent()->SetLightingChannels(false, false, true);
    SkinFill->GetLightComponent()->SetLightColor({.94f,.97f,1.f});
    SkinFill->GetLightComponent()->SetIntensity(2.65f);
    SkinFill->GetLightComponent()->SetCastShadows(false);
    for (float Side : {-1.f, 1.f})
    {
        auto* Lamp = NewObject<UPointLightComponent>(Room);
        Lamp->SetupAttachment(Gym);
        Lamp->SetRelativeLocation({Side*212,-532,181});
        Lamp->SetAttenuationRadius(320);
        Lamp->SetLightColor({.55f,.78f,1.f});
        Lamp->SetIntensity(640);
        Lamp->SetCastShadows(false);
        Lamp->RegisterComponent();
    }
}
