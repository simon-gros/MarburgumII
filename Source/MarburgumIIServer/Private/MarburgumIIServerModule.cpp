#include "Containers/Ticker.h"
#include "Engine/World.h"
#include "GameFramework/GameModeBase.h"
#include "GameFramework/PlayerController.h"
#include "GameFramework/PlayerState.h"
#include "HAL/PlatformProcess.h"
#include "MarburgumNetworkContract.h"
#include "Misc/CoreMisc.h"
#include "Modules/ModuleManager.h"

#if PLATFORM_WINDOWS
#include "Windows/WindowsHWrapper.h"
#endif

// Server-specific services belong here; gameplay authority is also enforced by server-only GameMode.
// For now the module emits authority-side admission telemetry used as network smoke evidence.
class FMarburgumIIServerModule : public IModuleInterface
{
public:
    virtual void StartupModule() override
    {
        WorldReadyHandle = FWorldDelegates::OnWorldInitializedActors.AddRaw(this, &FMarburgumIIServerModule::HandleWorldReady);
        PostLoginHandle = FGameModeEvents::GameModePostLoginEvent.AddRaw(this, &FMarburgumIIServerModule::HandlePostLogin);
        LogoutHandle = FGameModeEvents::GameModeLogoutEvent.AddRaw(this, &FMarburgumIIServerModule::HandleLogout);
        OpenStopEvent();
    }

    virtual void ShutdownModule() override
    {
        CloseStopEvent();
        FWorldDelegates::OnWorldInitializedActors.Remove(WorldReadyHandle);
        FGameModeEvents::GameModePostLoginEvent.Remove(PostLoginHandle);
        FGameModeEvents::GameModeLogoutEvent.Remove(LogoutHandle);
    }

private:
    // The Windows counterpart of SIGTERM (ADR-094). On Linux, SIGTERM asks the engine to exit cleanly, so logout and
    // world teardown save what they save. On Windows every console control event hard-terminates an -unattended
    // process (FWindowsPlatformMisc's ConsoleCtrlHandler), so a dedicated server opens the named event
    // Local\MarburgumIIServerStop-<pid> instead; whoever sets it (the smoke runners' Stop-SmokeRole, an operator's
    // service wrapper) gets the same clean exit.
    void OpenStopEvent()
    {
#if PLATFORM_WINDOWS
        if (!IsRunningDedicatedServer())
        {
            return;
        }
        const FString Name = FString::Printf(TEXT("Local\\MarburgumIIServerStop-%u"), FPlatformProcess::GetCurrentProcessId());
        StopEvent = ::CreateEventW(nullptr, /*bManualReset*/ 1, /*bInitialState*/ 0, *Name);
        if (!StopEvent)
        {
            UE_LOG(LogMarburgumNet, Warning, TEXT("MB2SERVER event=stop_event_failed name=%s error=%u"), *Name, ::GetLastError());
            return;
        }
        StopTicker = FTSTicker::GetCoreTicker().AddTicker(FTickerDelegate::CreateRaw(this, &FMarburgumIIServerModule::PollStopEvent), 0.25f);
        UE_LOG(LogMarburgumNet, Log, TEXT("MB2SERVER event=stop_event name=%s"), *Name);
#endif
    }

    bool PollStopEvent(float /*DeltaSeconds*/)
    {
#if PLATFORM_WINDOWS
        if (StopEvent && ::WaitForSingleObject(StopEvent, 0) == WAIT_OBJECT_0)
        {
            UE_LOG(LogMarburgumNet, Log, TEXT("MB2SERVER event=stop_requested source=windows_event"));
            RequestEngineExit(TEXT("MarburgumIIServer stop event"));
            StopTicker.Reset();
            return false;
        }
#endif
        return true;
    }

    void CloseStopEvent()
    {
        if (StopTicker.IsValid())
        {
            FTSTicker::GetCoreTicker().RemoveTicker(StopTicker);
            StopTicker.Reset();
        }
#if PLATFORM_WINDOWS
        if (StopEvent)
        {
            ::CloseHandle(StopEvent);
            StopEvent = nullptr;
        }
#endif
    }

    void HandleWorldReady(const FActorsInitializedParams& Params)
    {
        const UWorld* World = Params.World;
        if (!World || !World->IsGameWorld() || World->GetNetMode() != NM_DedicatedServer)
        {
            return;
        }

        // UEngine::LoadMap starts listening before actors are initialized.
        UE_LOG(LogMarburgumNet, Log, TEXT("%s role=server event=ready map=%s port=%d contract=%d"),
            MarburgumII::Network::SmokeLogPrefix,
            *World->GetMapName(),
            World->URL.Port,
            MarburgumII::Network::ContractVersion);
    }

    static bool IsNetworkedAuthority(const AGameModeBase* GameMode)
    {
        // Editor -game processes load server modules too; ignore their local standalone worlds.
        return GameMode && GameMode->GetNetMode() != NM_Standalone;
    }

    void HandlePostLogin(AGameModeBase* GameMode, APlayerController* NewPlayer)
    {
        if (!IsNetworkedAuthority(GameMode))
        {
            return;
        }
        UE_LOG(LogMarburgumNet, Log, TEXT("%s role=server event=login player=%d players=%d"),
            MarburgumII::Network::SmokeLogPrefix,
            NewPlayer && NewPlayer->PlayerState ? NewPlayer->PlayerState->GetPlayerId() : -1,
            GameMode->GetNumPlayers());
    }

    void HandleLogout(AGameModeBase* GameMode, AController* Exiting)
    {
        if (!IsNetworkedAuthority(GameMode))
        {
            return;
        }
        // Called before the exiting controller is cleaned up, so it is still counted.
        UE_LOG(LogMarburgumNet, Log, TEXT("%s role=server event=logout player=%d players=%d"),
            MarburgumII::Network::SmokeLogPrefix,
            Exiting && Exiting->PlayerState ? Exiting->PlayerState->GetPlayerId() : -1,
            FMath::Max(GameMode->GetNumPlayers() - 1, 0));
    }

    FDelegateHandle WorldReadyHandle;
    FDelegateHandle PostLoginHandle;
    FDelegateHandle LogoutHandle;
    FTSTicker::FDelegateHandle StopTicker;
#if PLATFORM_WINDOWS
    HANDLE StopEvent = nullptr;
#endif
};

IMPLEMENT_MODULE(FMarburgumIIServerModule, MarburgumIIServer)
