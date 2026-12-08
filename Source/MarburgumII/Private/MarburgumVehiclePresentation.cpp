#include "MarburgumVehicle.h"

#include "Components/AudioComponent.h"
#include "Components/PointLightComponent.h"
#include "Components/SpotLightComponent.h"
#include "Components/StaticMeshComponent.h"
#include "Engine/StaticMesh.h"
#include "Engine/StaticMeshSocket.h"
#include "Engine/World.h"
#include "Kismet/GameplayStatics.h"
#include "MarburgumGameState.h"
#include "MarburgumPilotLampFit.h"
#include "Misc/CommandLine.h"
#include "Misc/Parse.h"
#include "UObject/Package.h"
#include "MarburgumStreetLights.h"
#include "MarburgumVehicleSignals.h"
#include "Sound/SoundBase.h"

void AMarburgumVehicle::UpdateSignalsAuthority(bool bActive, double ForwardSpeed, uint8 BrokenLamps)
{
    using namespace MarburgumII::Vehicles::Signals;
    const double Now = GetWorld()->GetTimeSeconds();
    if (bActive && Now >= NextSignalSkyAt)
    {
        NextSignalSkyAt = Now + 1.0;
        FDateTime Utc;
        const FMarburgumWeather* Weather = AMarburgumGameState::WeatherOf(GetWorld());
        const bool bKnown = Weather && Weather->bKnown;
        const bool bPoorVisibility = bKnown && (Weather->Fog >= 0.35f || Weather->Precipitation >= 0.55f);
        if (AMarburgumGameState::WorldUtc(GetWorld(), Utc))
        {
            using namespace MarburgumII::StreetLights;
            const FSky Sky = SkyAt(Utc, bKnown ? Weather->CloudCover : 0.0, bKnown ? Weather->Fog : 0.0,
                bKnown ? Weather->Thunder : 0.0);
            bVehicleDark = WantsRunningLights(Sky.SunElevationDeg, SwitchOnDeg(Sky), bPoorVisibility, bVehicleDark);
        }
        else { bVehicleDark = bPoorVisibility; }
    }
    else if (!bActive) { NextSignalSkyAt = 0.0; }
    Motion.Signals = Pack(bActive, IsVehicleWrecked(), bVehicleDark, Brake, Throttle, ForwardSpeed, BrokenLamps);
    Motion.EngineLoad = (Motion.Signals & Powered) ? QuantizeLoad(Throttle) : 0;
}

void AMarburgumVehicle::SetVehicleLamp(int32 Index, float Intensity)
{
    using namespace MarburgumII::Vehicles::PilotLampFit;
    if (VehicleLamps.IsEmpty()) { VehicleLamps.SetNum(LampCount); }
    if (!VehicleLamps[Index] && Intensity > 0.f)
    {
        constexpr const TCHAR* SocketNames[LampCount] = { TEXT("HeadlightL"), TEXT("HeadlightR"),
            TEXT("TailLightL"), TEXT("TailLightR"), TEXT("ReverseLightL"), TEXT("ReverseLightR") };
        const bool bHead = Index < 2;
        const bool bReverse = Index >= 4;
        const double Side = Index % 2 == 0 ? -1.0 : 1.0;
        const auto* Definition = GetDefinition();
        if (!Definition) { return; }
        ULocalLightComponent* Lamp = nullptr;
        if (bHead)
        {
            auto* Beam = NewObject<USpotLightComponent>(this, NAME_None, RF_Transient);
            Beam->SetInnerConeAngle(13.f);
            Beam->SetOuterConeAngle(29.f);
            Beam->SetAttenuationRadius(2900.f);
            Beam->SetRelativeRotation(FRotator(-4, 0, 0));
            Lamp = Beam;
        }
        else
        {
            auto* Marker = NewObject<UPointLightComponent>(this, NAME_None, RF_Transient);
            Marker->SetAttenuationRadius(bReverse ? 370.f : 230.f);
            if (!bReverse) { Marker->SetLightColor(FLinearColor(1.f, 0.025f, 0.01f)); }
            Lamp = Marker;
        }
        const UStaticMesh* Mesh = Shell->GetStaticMesh();
        const UStaticMeshSocket* Socket = Mesh ? Mesh->FindSocket(SocketNames[Index]) : nullptr;
        const double End = Definition->BodyLength * 50.0 + 6.0;
        FVector Position(bHead ? End : -End, Side * Definition->BodyWidth * (bReverse ? 25.0 : 38.0), bHead ? 62.0 : 57.0);
        if (Socket) { Position = Socket->RelativeLocation; }
        const bool bPilotFit = !Socket && Mesh && Find(Mesh->GetOutermost()->GetName(), Index, Position);
        Lamp->SetupAttachment(Shell);
        Lamp->SetRelativeLocation(Position);
        Lamp->SetMobility(EComponentMobility::Movable);
        Lamp->SetCastShadows(false);
        Lamp->SetMaxDrawDistance(bHead ? 6500.f : 3300.f);
        Lamp->SetIntensity(Intensity);
        Lamp->RegisterComponent();
        VehicleLamps[Index] = Lamp;
#if WITH_DEV_AUTOMATION_TESTS
        static const bool bLogPilotFit = FParse::Param(FCommandLine::Get(), TEXT("MB2PilotLampEvidence"));
        if (bLogPilotFit && (Socket || bPilotFit))
        {
            UE_LOG(LogTemp, Display, TEXT("MB2PILOTLAMP vehicle=%s lamp=%s fit=%s position=%s"),
                *VehicleId.ToString(), SocketNames[Index], Socket ? TEXT("socket") : TEXT("measured"), *Position.ToString());
        }
#endif
    }
    else if (ULocalLightComponent* Lamp = VehicleLamps[Index])
    {
        Lamp->SetIntensity(Intensity);
        Lamp->SetVisibility(Intensity > 0.f);
    }
}

void AMarburgumVehicle::UpdateVehiclePresentation(float DeltaSeconds)
{
    using namespace MarburgumII::Vehicles::Signals;
    const uint8 State = Motion.Signals;
    if (PresentedSignals != State)
    {
        PresentedSignals = State;
        for (int32 Side = 0; Side < 2; ++Side)
        {
            const FLamps Output = Lamps(State, Side == 1);
            SetVehicleLamp(Side, Output.bHead ? 5200.f : 0.f);
            SetVehicleLamp(Side + 2, Output.bBrake ? 240.f : Output.bTail ? 48.f : 0.f);
            SetVehicleLamp(Side + 4, Output.bReverse ? 170.f : 0.f);
        }
    }
    if (!EngineLoopSound) { return; }
    if (!(State & Powered))
    {
        if (EngineLoop && EngineLoop->IsPlaying()) { EngineLoop->Stop(); }
        return;
    }
    if (!EngineLoop)
    {
        EngineLoop = NewObject<UAudioComponent>(this, NAME_None, RF_Transient);
        EngineLoop->SetupAttachment(Shell);
        EngineLoop->SetAutoActivate(false);
        EngineLoop->SetSound(EngineLoopSound);
        EngineLoop->RegisterComponent();
    }
    if (!EngineLoop->IsPlaying()) { EngineLoop->Play(); }
    PresentedEnginePitch = FMath::FInterpTo(PresentedEnginePitch, EnginePitch(Motion.ForwardSpeed, Motion.EngineLoad), DeltaSeconds, 5.f);
    const double Now = GetWorld()->GetTimeSeconds();
    if (Now >= NextEngineAudioUpdate)
    {
        NextEngineAudioUpdate = Now + 0.05;
        EngineLoop->SetPitchMultiplier(PresentedEnginePitch);
    }
}

bool AMarburgumVehicle::TryHornAuthority(const APlayerState* Driver)
{
    if (!HasAuthority() || !IsDriver(Driver) || IsVehicleWrecked() || !HornSound) { return false; }
    const double Now = GetWorld()->GetTimeSeconds();
    if (Now - LastHornAt < 0.65) { return false; }
    LastHornAt = Now;
    MulticastHorn();
    return true;
}

void AMarburgumVehicle::MulticastHorn_Implementation()
{
    if (HornSound && GetNetMode() != NM_DedicatedServer)
    {
        UGameplayStatics::PlaySoundAtLocation(this, HornSound, GetActorLocation());
    }
}
