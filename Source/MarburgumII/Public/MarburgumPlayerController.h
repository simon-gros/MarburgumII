#pragma once

#include "CoreMinimal.h"
#include "GameFramework/PlayerController.h"
#include "MarburgumChatTypes.h"
#include "MarburgumCombatTypes.h"
#include "MarburgumGameState.h"
#include "MarburgumInteractionTypes.h"
#include "MarburgumPlayerController.generated.h"

class AMarburgumDoor;
class AMarburgumInteractable;
class AMarburgumVehicle;

/** The client's mirror of what interacting with a mission target would do (MarburgumMissionLogic.h). */
struct FMarburgumMissionPreview
{
    /** MarburgumII::Missions::EPlanAction as a number, so this header needs no shared-module include. */
    uint8 Action = 0;
    FName MissionId;
    FName StageId;
    FName MissingItem;
    FName Prerequisite;
};

DECLARE_MULTICAST_DELEGATE_TwoParams(FMarburgumRequestResultEvent, const FGuid& /*OperationId*/, EMarburgumRequestOutcome /*Outcome*/);
DECLARE_MULTICAST_DELEGATE_OneParam(FMarburgumInteractionReceiptEvent, const FMarburgumInteractionReceipt& /*Receipt*/);
/** The server's answer to getting into or out of a car: action enter|exit, a wire reason when refused. */
DECLARE_MULTICAST_DELEGATE_ThreeParams(FMarburgumVehicleResultEvent, bool /*bOk*/, FName /*Action*/, FName /*Reason*/);
/** The server's ruling on one of this player's swings (ADR-041). */
DECLARE_MULTICAST_DELEGATE_OneParam(FMarburgumCombatResultEvent, const FMarburgumCombatResult& /*Result*/);

/**
 * Player-owned RPC boundary: the server derives sender identity from PlayerState,
 * never from the client's payload. Private chat is not replicated to bystanders.
 * Clients submit requests; only the server decides and commits outcomes.
 */
UCLASS()
class MARBURGUMII_API AMarburgumPlayerController : public APlayerController
{
    GENERATED_BODY()

public:
    virtual void BeginPlay() override;
    virtual void SetupInputComponent() override;
    virtual void PlayerTick(float DeltaTime) override;

    /** Request a plain-text message for all connected players on this logical server. */
    UFUNCTION(BlueprintCallable, Category = "Marburgum|Chat")
    void SendGeneralChat(const FString& Text);

    /** RecipientPlayerId is session-scoped; use the connected player list, not display names. */
    UFUNCTION(BlueprintCallable, Category = "Marburgum|Chat")
    void SendPrivateChat(int32 RecipientPlayerId, const FString& Text);

    /** Submit an idempotent operation. Re-sending the same id must never apply twice. */
    UFUNCTION(Server, Reliable)
    void ServerSubmitOperation(FGuid OperationId);

    /** Ask the server to change the network contract version. Clients hold no such authority. */
    UFUNCTION(Server, Reliable)
    void ServerRequestContractVersion(int32 RequestedVersion);

    /** Client-local notification when the server answers a request. */
    FMarburgumRequestResultEvent OnRequestResult;

    /**
     * Client: the interactable the prompt offers and E would request — the nearest one whose range
     * contains this player's pawn. Proximity mirrors the original Marburgum interaction ranges.
     */
    AMarburgumInteractable* FindInteractionCandidate() const;

    /** Client: the nearer of a door and an interactable, each inside its own range. Cars are decided first. */
    AActor* FindUseCandidate() const;

    /** Client: request the current candidate with a fresh operation id (bound to E). */
    void RequestInteract();

    /**
     * Client: ask the server to swing Door, without the reach check E makes here first. Test drivers use it to show
     * that the server refuses a door out of reach; the server checks everything either way.
     */
    void SubmitDoorToggle(AMarburgumDoor* Door);

    /**
     * Client: submit an interaction request with an explicit operation id. Re-submitting the same id
     * is safe: the server answers Duplicate and changes nothing.
     */
    void SubmitInteraction(const FGuid& OperationId, AMarburgumInteractable* Target);

    /**
     * Client: decide at a mission choice stage (ADR-049). Like SubmitInteraction: the same id is safe to resend,
     * and the answer arrives as an interaction receipt.
     */
    void SubmitMissionChoice(const FGuid& OperationId, AMarburgumInteractable* Target, FName MissionId, FName ChoiceId);

    /**
     * Client: buy or sell Quantity of ItemId at the counter Target keeps (ADR-060). Like SubmitInteraction: the same
     * id is safe to resend, and the answer arrives as an interaction receipt. The server sets every price.
     */
    /** Local: take a photograph with the camera in custody (ADR-081); the server decides what was in frame. */
    void RequestPhotograph();
    void RequestGamepadPhotograph();
    void RequestVehicleHorn();

    void SubmitTrade(const FGuid& OperationId, AMarburgumInteractable* Target, EMarburgumTradeAction Action, FName ItemId, int32 Quantity);

    /**
     * Client: put ItemId in equipment slot SlotId, or empty the slot when ItemId is None (ADR-085). Like SubmitInteraction:
     * the same id is safe to resend, and the answer arrives as an interaction receipt. It does not touch the pending
     * interaction the E prompt shows; the sheet that asked tracks its own operation.
     */
    void SubmitEquip(const FGuid& OperationId, FName SlotId, FName ItemId);

    /** Client: the counter keeper B would open, the interaction candidate when it keeps a counter. */
    AMarburgumInteractable* FindShopCandidate() const;

    /**
     * Client: what pressing E at Target would mean for this player's missions, mirrored from the server's rule
     * (MarburgumMissionLogic.h) so the prompt and the choice panel can say it. The server still decides.
     */
    bool PlanMissionInteraction(const AMarburgumInteractable& Target, struct FMarburgumMissionPreview& OutPreview) const;

    /** Client: the request awaiting a receipt, if any (expires after ReceiptTimeoutSeconds). */
    bool GetPendingInteraction(FGuid& OutOperationId, TWeakObjectPtr<AMarburgumInteractable>& OutTarget) const;

    /** Client-local notification when the server answers an interaction request. */
    FMarburgumInteractionReceiptEvent OnInteractionReceipt;

    // ---- Vehicles (ADR-039) ----

    /**
     * Client: the car E would get this player into, and which seat: the nearest car with a free seat whose
     * door is within reach (the driver's whenever it is). Null while seated or when none is in reach.
     */
    AMarburgumVehicle* FindVehicleCandidate(FName& OutSeat) const;

    /** Client: ask to get into a car (seat None = the driver's) or out of the one this pawn sits in. */
    void RequestEnterVehicle(AMarburgumVehicle* Vehicle, FName SeatId);
    void RequestExitVehicle();

    /** Client: true from a request until the server's answer (or ReceiptTimeoutSeconds). */
    bool IsVehicleRequestPending() const;

    /**
     * Client, test drivers only: hold these pedals instead of the keyboard's until cleared. Throttle -1..1,
     * brake 0..1, steer -1 (left)..1 (right). The server still decides what the car does.
     */
    void SetDrivingOverride(float Throttle, float Brake, float Steer, bool bHandbrake);
    void ClearDrivingOverride();

    /**
     * Client: the player is typing in a text field (chat). Keys a text box does not take (Shift) still reach the
     * game, so running and driving ignore the keyboard meanwhile.
     */
    void SetTyping(bool bInTyping) { bTyping = bInTyping; }
    bool IsTyping() const { return bTyping; }

    /** Client-local notification when the server answers a vehicle request. */
    FMarburgumVehicleResultEvent OnVehicleResult;

    /** Client-local notification when the server rules on one of this player's swings. */
    FMarburgumCombatResultEvent OnCombatResult;

    /** Server -> owning client: how a swing went. Sent by the pawn, which rules it. */
    UFUNCTION(Client, Reliable)
    void ClientReceiveCombatResult(const FMarburgumCombatResult& Result);

    /** Server-approved deliveries only. Local history is bounded and nonpersistent. */
    UPROPERTY(BlueprintAssignable, Category = "Marburgum|Chat")
    FMarburgumChatMessageEvent OnChatReceived;

    UPROPERTY(BlueprintReadOnly, Transient, Category = "Marburgum|Chat")
    TArray<FMarburgumChatMessage> RecentChat;

protected:
    UFUNCTION(Client, Reliable)
    void ClientReceiveRequestResult(FGuid OperationId, EMarburgumRequestOutcome Outcome);

    /** The server decides; the client only names the operation and the target it chose. */
    UFUNCTION(Server, Reliable)
    void ServerRequestInteraction(FGuid OperationId, AMarburgumInteractable* Target);

    /** The server checks the distance and swings the door. A swing already going reverses. */
    UFUNCTION(Server, Reliable)
    void ServerToggleDoor(AMarburgumDoor* Door);

    /**
     * The client names the decision; the server checks it is due, affordable and in reach. Ids travel as text, not
     * FName: the engine turns every FName a client sends into a permanent name-table entry (QA 2026-11-19, S5).
     */
    UFUNCTION(Server, Reliable)
    void ServerRequestMissionChoice(FGuid OperationId, AMarburgumInteractable* Target, const FString& MissionId, const FString& ChoiceId);

    /** The client names the goods and how many; the server prices them, checks the hours, shelf, purse and reach. */
    UFUNCTION(Server, Reliable)
    void ServerRequestTrade(FGuid OperationId, AMarburgumInteractable* Target, EMarburgumTradeAction Action, const FString& ItemId,
        int32 Quantity);

    UFUNCTION(Client, Reliable)
    void ClientReceiveInteractionReceipt(const FMarburgumInteractionReceipt& Receipt);

    /** Pitch and yaw are the client's look, compressed the way the engine compresses a control rotation. */
    UFUNCTION(Server, Reliable)
    void ServerRequestPhotograph(FGuid OperationId, int32 PitchShort, int32 YawShort);

    /** Slot and item travel as text, like the trade ids; an empty item asks to empty the slot. */
    UFUNCTION(Server, Reliable)
    void ServerRequestEquip(FGuid OperationId, const FString& SlotId, const FString& ItemId);

    /** SeatId empty asks for the driver's seat. Text, like the mission and trade ids above. */
    UFUNCTION(Server, Reliable)
    void ServerEnterVehicle(AMarburgumVehicle* Vehicle, const FString& SeatId);

    UFUNCTION(Server, Reliable)
    void ServerExitVehicle();

    /** The driver's held intent; unreliable and resent while held, so a lost packet only delays it. */
    UFUNCTION(Server, Unreliable)
    void ServerSetVehicleInput(float Throttle, float Brake, float Steer, bool bHandbrake);

    UFUNCTION(Server, Unreliable)
    void ServerVehicleHorn();

    UFUNCTION(Client, Reliable)
    void ClientReceiveVehicleResult(bool bOk, FName Action, FName Reason);

private:
    AMarburgumGameState* GetMarburgumGameState() const;

    UFUNCTION(Server, Reliable)
    void ServerSendChat(EMarburgumChatChannel Channel, int32 RecipientPlayerId, const FString& RawText);

    UFUNCTION(Client, Reliable)
    void ClientReceiveChat(const FMarburgumChatMessage& Message);

    void SendSystemNotice(const FString& Notice);
    void RequestChatFocus();
    void RequestToggleInventory();
    void RequestToggleJournal();
    void RequestBack();
    void RequestCancel();
    void RequestToggleCharacter();
    void RequestToggleSkills();
    void RequestToggleShop();

    /** Shared request budget for interactions and vehicle requests (MaxRequestsPerSecond). */
    bool AdmitRequest(const TCHAR* What);
    /** While seated, keep reporting the camera to the server: it is where the server sends this player the world from. */
    void KeepServerViewWithSeat();
    void UpdateDriving();

    double VehicleRequestAt = -1000.0;
    bool bTyping = false;
    bool bDrivingOverride = false;
    float OverrideThrottle = 0.f;
    float OverrideBrake = 0.f;
    float OverrideSteer = 0.f;
    bool bOverrideHandbrake = false;
    float SentThrottle = 0.f;
    float SentBrake = 0.f;
    float SentSteer = 0.f;
    bool bSentHandbrake = false;
    double SentAt = -1000.0;
    bool bConfirmDrivingNeutral = false;
    TWeakObjectPtr<AMarburgumVehicle> LastInputCar;

    FGuid PendingOperationId;
    TWeakObjectPtr<AMarburgumInteractable> PendingTarget;
    double PendingSinceSeconds = 0.0;

    double RequestWindowStartSeconds = 0.0;
    int32 RequestsInWindow = 0;

    double LastAcceptedAt = -10000.0;
    double LastSystemNoticeAt = -10000.0;
    TArray<double> AcceptedTimestamps;
    int32 NextMessageSequence = 0;
};
