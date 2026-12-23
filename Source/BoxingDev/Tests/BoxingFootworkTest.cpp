#include "../BoxingFootwork.h"

#if WITH_DEV_AUTOMATION_TESTS
#include "Misc/AutomationTest.h"

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FBoxingFootworkTest, "BoxingDev.Movement.PlantAndRecover",
    EAutomationTestFlags::ClientContext | EAutomationTestFlags::ProductFilter)

bool FBoxingFootworkTest::RunTest(const FString& Parameters)
{
    for (int32 Rate : {15,30,60,120})
    {
        const float Dt = 1.f / FMath::Max(Rate,60);
        double MinWidth = 100., MinDepth = 100., MaxDrift = 0., MaxRotation = 0.;
        double MaxStart = 0., MaxStop = 0.;
        for (bool Southpaw : {false,true})
        {
            for (int32 Line = 0; Line < 10; ++Line)
            {
                FBoxingFootwork Feet;
                FTransform Root(FRotator(0,174,0),FVector(0,0,27));
                Feet.Reset(Root,Southpaw);
                FVector Velocity = FVector::ZeroVector;
                const bool Arc = Line >= 8;
                const FVector Input = FRotator(0, Line*45., 0).Vector();
                int32 First = INDEX_NONE;
                double Settle = 0.;
                // Whole render frames surround the same <= 1/60 s slices as the pawn.
                for (int32 Frame = 0; Frame < 2*Rate; ++Frame)
                {
                    for (int32 Slice = 0; Slice < FMath::Max(60/Rate,1); ++Slice)
                    {
                        const double Time = double(Frame)/Rate + Slice*double(Dt);
                        const bool Stop = Time >= 1.25;
                        const double Turn = Arc && !Stop ? (Line == 8 ? 72. : -72.)*Dt : 0.;
                        const FVector Intent = Stop ? FVector::ZeroVector : Arc ?
                            Root.GetUnitAxis(EAxis::Y)*(Line == 8 ? -1 : 1) :
                            Root.TransformVectorNoScale(Input)*(Time < .65 ? 1 : -1);
                        Velocity = FBoxingFootwork::TravelVelocity(Velocity,Intent,Root.GetUnitAxis(EAxis::X),1.f,Dt);
                        Root.AddToTranslation(Velocity*Dt);
                        Root.SetRotation(FRotator(0,Root.Rotator().Yaw+Turn,0).Quaternion());
                        const FBoxingFootwork Old = Feet;
                        Feet.Advance(Root,Velocity,Southpaw,false,Dt);
                        const int32 Swing = Old.MovingFoot != INDEX_NONE ? Old.MovingFoot : Feet.MovingFoot;
                        if (Swing != INDEX_NONE)
                        {
                            if (First == INDEX_NONE)
                            {
                                First = Swing;
                                MaxStart = FMath::Max(MaxStart,Time+Dt);
                            }
                            const int32 Support = 1-Swing;
                            MaxDrift = FMath::Max(MaxDrift,FVector::Dist(Feet.Feet[Support],Old.Feet[Support]));
                            MaxRotation = FMath::Max(MaxRotation,FMath::Abs(Feet.Yaw[Support]-Old.Yaw[Support]));
                        }
                        const FVector Span = Root.InverseTransformVectorNoScale(Feet.Feet[1]-Feet.Feet[0]);
                        MinWidth = FMath::Min(MinWidth,Span.Y);
                        MinDepth = FMath::Min(MinDepth,Southpaw ? Span.X : -Span.X);
                        if (Stop && (Swing != INDEX_NONE || !Velocity.IsNearlyZero())) Settle = Time+Dt-1.25;
                    }
                }
                MaxStop = FMath::Max(MaxStop,Settle);
                if (!Arc && Line%2 == 0)
                {
                    const int32 Expected = Line==2 ? 1 : Line==6 ? 0 : ((Line==0) != Southpaw ? 0 : 1);
                    TestEqual(TEXT("First foot opens in travel direction"),First,Expected);
                }
                TestTrue(TEXT("Short recovery with both feet down"),First!=INDEX_NONE && Feet.MovingFoot==INDEX_NONE &&
                    Feet.Feet[0].Equals(FBoxingFootwork::Anchor(Root,0,Southpaw),.51) &&
                    Feet.Feet[1].Equals(FBoxingFootwork::Anchor(Root,1,Southpaw),.51));
            }
        }
        AddInfo(FString::Printf(TEXT("Footwork %d FPS: first lift <= %.1f ms, settle <= %.1f ms, minimum width %.2f cm, depth %.2f cm, support drift %.3f cm / %.3f deg"),
            Rate,MaxStart*1000,MaxStop*1000,MinWidth,MinDepth,MaxDrift,MaxRotation));
        TestTrue(TEXT("Support stays still through turns"),MaxDrift < .01 && MaxRotation < .01);
        TestTrue(TEXT("Stance never crosses or squares up"),MinWidth > 10. && MinDepth > 20.);
        TestTrue(TEXT("Step and recovery remain responsive"),MaxStart <= .075 && MaxStop < .5);
    }
    return true;
}
#endif
