#include "MarburgumPlayerController.h"

#include "MarburgumAuthorityService.h"
#include "MarburgumClientUiHooks.h"
#include "MarburgumChatPolicy.h"
#include "MarburgumCombatContract.h"
#include "MarburgumGameplayContract.h"
#include "MarburgumCharacter.h"
#include "MarburgumDoor.h"
#include "MarburgumInteractable.h"
#include "MarburgumMissionLogic.h"
#include "MarburgumNetworkContract.h"
#include "MarburgumPlayerState.h"
#include "MarburgumVehicle.h"
#include "MarburgumVehicleContract.h"
#include "MarburgumDriverInput.h"
#include "GameFramework/PlayerInput.h"
#include "Components/InputComponent.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "GameFramework/Pawn.h"
#include "HAL/PlatformTime.h"
#include "GameFramework/PlayerState.h"
#include "Camera/PlayerCameraManager.h"
#include "InputCoreTypes.h"

namespace
{
    constexpr int32 MaxLocalMessages = 80;
    constexpr double MinimumSpacingSeconds = 0.8;
    constexpr double WindowSeconds = 10.0;
    constexpr int32 MaxMessagesPerWindow = 8;

    const TCHAR* OutcomeName(EMarburgumRequestOutcome Outcome)
    {
        return MarburgumII::Gameplay::ToString(Outcome);
    }

    // Catalogue ids cross from client to server as text and become names only once the catalogue knows them. The
    // engine makes a name of every string a client sends in an FName parameter, and names are never freed, so FName
    // RPC parameters let any client grow the server's name table for as long as it stays connected (QA 2026-11-19,
    // S5). Unknown text becomes NAME_None, which no mission, choice or item uses, so the authority refuses it as before.
    FString IdText(FName Id)
    {
        return Id.IsNone() ? FString() : Id.ToString();
    }

    FName KnownMission(const FString& Id)
    {
        return MarburgumII::Gameplay::FindMission(Id) ? FName(*Id) : NAME_None;
    }

    FName KnownChoice(const FString& MissionId, const FString& ChoiceId)
    {
        using namespace MarburgumII::Gameplay;
        if (const FMissionDefinition* Mission = FindMission(MissionId))
        {
            for (int32 Index = 0; Index < Mission->StageCount; ++Index)
            {
                if (FindChoice(Mission->Stages[Index], ChoiceId))
                {
                    return FName(*ChoiceId);
                }
            }
        }
        return NAME_None;
    }

    FName KnownItem(const FString& Id)
    {
        return MarburgumII::Gameplay::FindItem(Id) ? FName(*Id) : NAME_None;
    }

    FName KnownSlot(const FString& Id)
    {
        return MarburgumII::Gameplay::FindEquipmentSlot(Id) ? FName(*Id) : NAME_None;
    }
}

void AMarburgumPlayerController::BeginPlay()
{
    Super::BeginPlay();
    if (IsLocalController())
    {
        FMarburgumClientUiHooks::OnLocalPlayerReady().Broadcast(this);
    }
}

void AMarburgumPlayerController::SetupInputComponent()
{
    Super::SetupInputComponent();
    if (InputComponent)
    {
        InputComponent->BindKey(EKeys::Enter, IE_Pressed, this, &AMarburgumPlayerController::RequestChatFocus);
        InputComponent->BindKey(EKeys::E, IE_Pressed, this, &AMarburgumPlayerController::RequestInteract);
        InputComponent->BindKey(EKeys::I, IE_Pressed, this, &AMarburgumPlayerController::RequestToggleInventory);
        InputComponent->BindKey(EKeys::J, IE_Pressed, this, &AMarburgumPlayerController::RequestToggleJournal);
        InputComponent->BindKey(EKeys::C, IE_Pressed, this, &AMarburgumPlayerController::RequestToggleCharacter);
        InputComponent->BindKey(EKeys::K, IE_Pressed, this, &AMarburgumPlayerController::RequestToggleSkills);
        InputComponent->BindKey(EKeys::Escape, IE_Pressed, this, &AMarburgumPlayerController::RequestBack);
        // B opens the counter of the shopkeeper in reach (ADR-060); E still talks to them.
        InputComponent->BindKey(EKeys::B, IE_Pressed, this, &AMarburgumPlayerController::RequestToggleShop);
        // P takes a photograph with the camera in custody (ADR-081).
        InputComponent->BindKey(EKeys::P, IE_Pressed, this, &AMarburgumPlayerController::RequestPhotograph);
        InputComponent->BindKey(EKeys::H, IE_Pressed, this, &AMarburgumPlayerController::RequestVehicleHorn);
        InputComponent->BindKey(EKeys::Gamepad_LeftThumbstick, IE_Pressed, this, &AMarburgumPlayerController::RequestVehicleHorn);
        // The same requests from a gamepad: A interacts, the right trigger is the shutter, View and Y open the Journal and
        // the Inventory, B closes a counter or decision and Menu is Escape. A screen that owns the keys reads the pad itself.
        InputComponent->BindKey(EKeys::Gamepad_FaceButton_Bottom, IE_Pressed, this, &AMarburgumPlayerController::RequestInteract);
        InputComponent->BindKey(EKeys::Gamepad_RightTrigger, IE_Pressed, this, &AMarburgumPlayerController::RequestGamepadPhotograph);
        InputComponent->BindKey(EKeys::Gamepad_Special_Left, IE_Pressed, this, &AMarburgumPlayerController::RequestToggleJournal);
        InputComponent->BindKey(EKeys::Gamepad_FaceButton_Top, IE_Pressed, this, &AMarburgumPlayerController::RequestToggleInventory);
        InputComponent->BindKey(EKeys::Gamepad_FaceButton_Right, IE_Pressed, this, &AMarburgumPlayerController::RequestCancel);
        InputComponent->BindKey(EKeys::Gamepad_Special_Right, IE_Pressed, this, &AMarburgumPlayerController::RequestBack);
        // The wheel and Page Up/Down scroll an open management screen taller than the screen (QA 2026-11-19).
        const TPair<FKey, float> ScrollKeys[] = {
            { EKeys::MouseScrollUp, -3.f }, { EKeys::MouseScrollDown, 3.f }, { EKeys::PageUp, -12.f }, { EKeys::PageDown, 12.f } };
        for (const TPair<FKey, float>& Scroll : ScrollKeys)
        {
            FInputKeyBinding Binding(FInputChord(Scroll.Key), IE_Pressed);
            Binding.KeyDelegate.GetDelegateForManualSet().BindWeakLambda(this, [this, Lines = Scroll.Value]()
            {
                if (IsLocalController())
                {
                    FMarburgumClientUiHooks::OnScrollRequested().Broadcast(this, Lines);
                }
            });
            InputComponent->KeyBindings.Add(Binding);
        }
        // Number keys pick an option in an open choice panel (ADR-049).
        const FKey Numbers[] = { EKeys::One, EKeys::Two, EKeys::Three, EKeys::Four, EKeys::Five, EKeys::Six };
        for (int32 Index = 0; Index < UE_ARRAY_COUNT(Numbers); ++Index)
        {
            FInputKeyBinding Binding(FInputChord(Numbers[Index]), IE_Pressed);
            Binding.KeyDelegate.GetDelegateForManualSet().BindWeakLambda(this, [this, Index]()
            {
                if (IsLocalController())
                {
                    FMarburgumClientUiHooks::OnNumberKeyPressed().Broadcast(this, Index + 1);
                }
            });
            InputComponent->KeyBindings.Add(Binding);
        }
    }
}

void AMarburgumPlayerController::RequestToggleInventory()
{
    if (IsLocalController())
    {
        FMarburgumClientUiHooks::OnInventoryToggleRequested().Broadcast(this);
    }
}

void AMarburgumPlayerController::RequestBack()
{
    if (IsLocalController())
    {
        FMarburgumClientUiHooks::OnBackRequested().Broadcast(this);
    }
}

void AMarburgumPlayerController::RequestCancel()
{
    if (IsLocalController())
    {
        FMarburgumClientUiHooks::OnCancelRequested().Broadcast(this);
    }
}

void AMarburgumPlayerController::RequestToggleJournal()
{
    if (IsLocalController())
    {
        FMarburgumClientUiHooks::OnJournalToggleRequested().Broadcast(this);
    }
}

void AMarburgumPlayerController::RequestToggleSkills()
{
    if (IsLocalController())
    {
        FMarburgumClientUiHooks::OnSkillsToggleRequested().Broadcast(this);
    }
}

void AMarburgumPlayerController::RequestToggleShop()
{
    if (IsLocalController())
    {
        // With no counter in reach this closes an open panel, if any.
        FMarburgumClientUiHooks::OnShopToggleRequested().Broadcast(this, FindShopCandidate());
    }
}

AMarburgumInteractable* AMarburgumPlayerController::FindShopCandidate() const
{
    AMarburgumInteractable* Target = FindInteractionCandidate();
    return Target && !Target->GetShopId().IsNone() ? Target : nullptr;
}

void AMarburgumPlayerController::RequestToggleCharacter()
{
    if (IsLocalController())
    {
        FMarburgumClientUiHooks::OnCharacterToggleRequested().Broadcast(this);
    }
}

AMarburgumInteractable* AMarburgumPlayerController::FindInteractionCandidate() const
{
    const APawn* Body = GetPawn();
    UWorld* World = GetWorld();
    if (!Body || !World)
    {
        return nullptr;
    }
    // A handful of placed objects per map; spatial queries arrive with the city (Stage 3).
    AMarburgumInteractable* Best = nullptr;
    double BestDistanceSquared = TNumericLimits<double>::Max();
    for (TActorIterator<AMarburgumInteractable> It(World); It; ++It)
    {
        const double DistanceSquared = FVector::DistSquared(Body->GetActorLocation(), It->GetActorLocation());
        if (DistanceSquared <= FMath::Square(It->InteractionRange) && DistanceSquared < BestDistanceSquared)
        {
            Best = *It;
            BestDistanceSquared = DistanceSquared;
        }
    }
    return Best;
}

AActor* AMarburgumPlayerController::FindUseCandidate() const
{
    const APawn* Body = GetPawn();
    UWorld* World = GetWorld();
    if (!Body || !World)
    {
        return nullptr;
    }
    const FVector At = Body->GetActorLocation();
    AActor* Best = nullptr;
    double BestDistanceSquared = TNumericLimits<double>::Max();
    // Doors are measured from the middle of the doorway, not the hinge. The body turns to follow movement
    // (bOrientRotationToMovement), so the way it last walked is not the way the camera is looking: a player who
    // stopped and turned to a door would otherwise keep the one behind their torso. The look wins. A door behind
    // that look counts for more distance than one ahead, so the door they face wins between two in reach.
    const FVector Facing = GetControlRotation().Vector().GetSafeNormal2D();
    for (TActorIterator<AMarburgumDoor> It(World); It; ++It)
    {
        if (!It->IsWithinReach(At))
        {
            continue;
        }
        const FVector ToDoor = It->GetDoorwayCentre() - At;
        const double Behind = FVector::DotProduct(ToDoor.GetSafeNormal2D(), Facing) < 0.0 ? 2.0 : 1.0;
        const double DistanceSquared = ToDoor.SizeSquared2D() * Behind;
        if (DistanceSquared < BestDistanceSquared)
        {
            Best = *It;
            BestDistanceSquared = DistanceSquared;
        }
    }
    if (AMarburgumInteractable* Interactable = FindInteractionCandidate())
    {
        const double DistanceSquared = FVector::DistSquared(At, Interactable->GetActorLocation());
        if (DistanceSquared <= FMath::Square(Interactable->InteractionRange) && DistanceSquared < BestDistanceSquared)
        {
            Best = Interactable;
        }
    }
    return Best;
}

void AMarburgumPlayerController::RequestInteract()
{
    FGuid Pending;
    TWeakObjectPtr<AMarburgumInteractable> PendingObject;
    if (!IsLocalController() || GetPendingInteraction(Pending, PendingObject) || IsVehicleRequestPending())
    {
        return; // One request in flight at a time; the prompt shows it as waiting.
    }
    // The same key gets in and out of cars, and a car in reach comes first (the original's
    // toggle_vehicle_or_interact).
    const AMarburgumCharacter* Body = Cast<AMarburgumCharacter>(GetPawn());
    if (Body && Body->GetSeatedVehicle())
    {
        RequestExitVehicle();
        return;
    }
    FName Seat;
    if (AMarburgumVehicle* Car = FindVehicleCandidate(Seat))
    {
        RequestEnterVehicle(Car, Seat);
        return;
    }
    if (AMarburgumDoor* Door = Cast<AMarburgumDoor>(FindUseCandidate()))
    {
        ServerToggleDoor(Door);
        return;
    }
    if (AMarburgumInteractable* Target = FindInteractionCandidate())
    {
        // A decision due here is made in the choice panel, which sends the choice itself.
        FMarburgumMissionPreview Preview;
        if (PlanMissionInteraction(*Target, Preview)
            && Preview.Action == static_cast<uint8>(MarburgumII::Missions::EPlanAction::ChoiceRequired))
        {
            FMarburgumClientUiHooks::OnMissionChoiceRequested().Broadcast(this, Target, Preview.MissionId);
            return;
        }
        SubmitInteraction(FGuid::NewGuid(), Target);
    }
}

void AMarburgumPlayerController::SubmitDoorToggle(AMarburgumDoor* Door)
{
    if (IsLocalController() && Door)
    {
        ServerToggleDoor(Door);
    }
}

bool AMarburgumPlayerController::PlanMissionInteraction(const AMarburgumInteractable& Target, FMarburgumMissionPreview& OutPreview) const
{
    using namespace MarburgumII::Missions;
    const AMarburgumPlayerState* State = GetPlayerState<AMarburgumPlayerState>();
    if (!State || !State->AreMissionsKnown() || !State->IsInventoryKnown() || Target.IsItemSource())
    {
        return false;
    }
    TMap<FString, FProgressView> Views;
    for (const FMarburgumMissionState& Progress : State->GetMissions())
    {
        Views.Add(Progress.MissionId.ToString(), { Progress.StageId.ToString(), Progress.bCompleted, Progress.Outcome.IsNone() ? FString() : Progress.Outcome.ToString() });
    }
    const FPlan Plan = PlanInteraction(Target.InteractableId.ToString(),
        [&Views](const FString& Mission) { return Views.Find(Mission); },
        [State](const FString& Item) { return State->CountItem(FName(*Item)); });
    OutPreview.Action = static_cast<uint8>(Plan.Action);
    OutPreview.MissionId = Plan.Mission ? FName(Plan.Mission->Id) : NAME_None;
    OutPreview.StageId = Plan.Stage ? FName(Plan.Stage->Id) : NAME_None;
    OutPreview.MissingItem = Plan.MissingItem.IsEmpty() ? NAME_None : FName(*Plan.MissingItem);
    OutPreview.Prerequisite = Plan.Prerequisite.IsEmpty() ? NAME_None : FName(*Plan.Prerequisite);
    return true;
}

void AMarburgumPlayerController::SubmitMissionChoice(const FGuid& OperationId, AMarburgumInteractable* Target, FName MissionId, FName ChoiceId)
{
    if (!IsLocalController())
    {
        return;
    }
    PendingOperationId = OperationId;
    PendingTarget = Target;
    PendingSinceSeconds = FPlatformTime::Seconds();
    ServerRequestMissionChoice(OperationId, Target, IdText(MissionId), IdText(ChoiceId));
}

void AMarburgumPlayerController::ServerRequestMissionChoice_Implementation(FGuid OperationId, AMarburgumInteractable* Target,
    const FString& MissionText, const FString& ChoiceText)
{
    const FName MissionId = KnownMission(MissionText);
    const FName ChoiceId = KnownChoice(MissionText, ChoiceText);
    UWorld* World = GetWorld();
    if (!World || !AdmitRequest(TEXT("choice")))
    {
        return;
    }
    FMarburgumInteractionReceipt Receipt;
    if (UMarburgumAuthorityService* Authority = UMarburgumAuthorityService::Get(World))
    {
        Receipt = Authority->HandleMissionChoice(*this, OperationId, Target, MissionId, ChoiceId);
    }
    else
    {
        Receipt.OperationId = OperationId;
        Receipt.Outcome = EMarburgumRequestOutcome::Rejected;
        Receipt.Reason = EMarburgumInteractionReason::AuthorityUnavailable;
    }
    ClientReceiveInteractionReceipt(Receipt);
}

void AMarburgumPlayerController::SubmitTrade(const FGuid& OperationId, AMarburgumInteractable* Target, EMarburgumTradeAction Action,
    FName ItemId, int32 Quantity)
{
    if (!IsLocalController())
    {
        return;
    }
    PendingOperationId = OperationId;
    PendingTarget = Target;
    PendingSinceSeconds = FPlatformTime::Seconds();
    ServerRequestTrade(OperationId, Target, Action, IdText(ItemId), Quantity);
}

void AMarburgumPlayerController::ServerRequestTrade_Implementation(FGuid OperationId, AMarburgumInteractable* Target,
    EMarburgumTradeAction Action, const FString& ItemText, int32 Quantity)
{
    const FName ItemId = KnownItem(ItemText);
    UWorld* World = GetWorld();
    if (!World || !AdmitRequest(TEXT("trade")))
    {
        return;
    }
    FMarburgumInteractionReceipt Receipt;
    if (UMarburgumAuthorityService* Authority = UMarburgumAuthorityService::Get(World))
    {
        Receipt = Authority->HandleTrade(*this, OperationId, Target, Action, ItemId, Quantity);
    }
    else
    {
        Receipt.OperationId = OperationId;
        Receipt.Outcome = EMarburgumRequestOutcome::Rejected;
        Receipt.Reason = EMarburgumInteractionReason::AuthorityUnavailable;
    }
    ClientReceiveInteractionReceipt(Receipt);
}

void AMarburgumPlayerController::SubmitEquip(const FGuid& OperationId, FName SlotId, FName ItemId)
{
    if (IsLocalController())
    {
        ServerRequestEquip(OperationId, IdText(SlotId), ItemId.IsNone() ? FString() : IdText(ItemId));
    }
}

void AMarburgumPlayerController::ServerRequestEquip_Implementation(FGuid OperationId, const FString& SlotText, const FString& ItemText)
{
    // Unknown text never becomes a name: an unknown slot or item arrives as None and is refused by the rules.
    const FName SlotId = KnownSlot(SlotText);
    const FName ItemId = ItemText.IsEmpty() ? NAME_None : KnownItem(ItemText);
    UWorld* World = GetWorld();
    if (!World || !AdmitRequest(TEXT("equip")))
    {
        return;
    }
    FMarburgumInteractionReceipt Receipt;
    if (UMarburgumAuthorityService* Authority = UMarburgumAuthorityService::Get(World))
    {
        // An item text that names nothing is not an unequip: say so instead of emptying the slot.
        Receipt = !ItemText.IsEmpty() && ItemId.IsNone()
            ? Authority->HandleEquip(*this, OperationId, SlotId, FName(TEXT("unknown_item")))
            : Authority->HandleEquip(*this, OperationId, SlotId, ItemId);
    }
    else
    {
        Receipt.OperationId = OperationId;
        Receipt.Outcome = EMarburgumRequestOutcome::Rejected;
        Receipt.Reason = EMarburgumInteractionReason::AuthorityUnavailable;
    }
    ClientReceiveInteractionReceipt(Receipt);
}

void AMarburgumPlayerController::SubmitInteraction(const FGuid& OperationId, AMarburgumInteractable* Target)
{
    if (!IsLocalController())
    {
        return;
    }
    PendingOperationId = OperationId;
    PendingTarget = Target;
    PendingSinceSeconds = FPlatformTime::Seconds();
    ServerRequestInteraction(OperationId, Target);
}

bool AMarburgumPlayerController::GetPendingInteraction(FGuid& OutOperationId, TWeakObjectPtr<AMarburgumInteractable>& OutTarget) const
{
    if (!PendingOperationId.IsValid()
        || FPlatformTime::Seconds() - PendingSinceSeconds > MarburgumII::Gameplay::ReceiptTimeoutSeconds)
    {
        return false;
    }
    OutOperationId = PendingOperationId;
    OutTarget = PendingTarget;
    return true;
}

void AMarburgumPlayerController::ServerToggleDoor_Implementation(AMarburgumDoor* Door)
{
    UWorld* World = GetWorld();
    const APawn* Body = GetPawn();
    if (!World || !Body || !Door || !AdmitRequest(TEXT("door")))
    {
        return;
    }
    if (const AMarburgumCharacter* Rider = Cast<AMarburgumCharacter>(Body))
    {
        if (Rider->GetSeatedVehicle())
        {
            return;
        }
    }
    // A little slack for the client's view of its own position running ahead of the server's.
    if (!Door->IsWithinReach(Body->GetActorLocation(), 50.f))
    {
        UE_LOG(LogMarburgumNet, Log, TEXT("%s role=server event=door_refused player=%d building=%s reason=reach"),
            MarburgumII::Gameplay::InteractLogPrefix, PlayerState ? PlayerState->GetPlayerId() : -1, *Door->GetBuildingId().ToString());
        return;
    }
    const bool bWasOpen = Door->IsOpen();
    const bool bMoved = Door->ToggleAuthority();
    UE_LOG(LogMarburgumNet, Log, TEXT("%s role=server event=%s player=%d building=%s"), MarburgumII::Gameplay::InteractLogPrefix,
        !bMoved ? TEXT("door_refused_blocked") : (bWasOpen ? TEXT("door_closing") : TEXT("door_opening")),
        PlayerState ? PlayerState->GetPlayerId() : -1, *Door->GetBuildingId().ToString());
}

void AMarburgumPlayerController::RequestGamepadPhotograph()
{
    const AMarburgumCharacter* Body = Cast<AMarburgumCharacter>(GetPawn());
    if (!Body || !Body->IsDriving()) { RequestPhotograph(); }
}

void AMarburgumPlayerController::RequestPhotograph()
{
    if (!IsLocalController() || bTyping)
    {
        return;
    }
    const FGuid OperationId = FGuid::NewGuid();
    PendingOperationId = OperationId;
    PendingTarget = nullptr;
    PendingSinceSeconds = FPlatformTime::Seconds();
    FMarburgumClientUiHooks::OnPhotographTaken().Broadcast(this);
    // The mouse look is not in the last walk. Send it with the request; the server still places the eye.
    const FRotator View = GetControlRotation();
    ServerRequestPhotograph(OperationId, FRotator::CompressAxisToShort(View.Pitch), FRotator::CompressAxisToShort(View.Yaw));
}

void AMarburgumPlayerController::ServerRequestPhotograph_Implementation(FGuid OperationId, int32 PitchShort, int32 YawShort)
{
    // An idle pawn sends no move, and ServerUpdateCamera is unreliable and does not set this rotation, so a look
    // upward never arrived and a high sign sat just outside the cone (kvik, Velika kavarna). The eye and the trace
    // stay the server's. Pitch is clamped to a look a person can hold.
    const FRotator View(FMath::Clamp(FRotator::NormalizeAxis(FRotator::DecompressAxisFromShort(PitchShort)), -89.f, 89.f),
        FRotator::NormalizeAxis(FRotator::DecompressAxisFromShort(YawShort)), 0.f);
    SetControlRotation(View);
    UWorld* World = GetWorld();
    if (!World || !AdmitRequest(TEXT("photograph")))
    {
        return;
    }
    FMarburgumInteractionReceipt Receipt;
    if (UMarburgumAuthorityService* Authority = UMarburgumAuthorityService::Get(World))
    {
        Receipt = Authority->HandlePhotograph(*this, OperationId);
    }
    else
    {
        Receipt.OperationId = OperationId;
        Receipt.Outcome = EMarburgumRequestOutcome::Rejected;
        Receipt.Reason = EMarburgumInteractionReason::AuthorityUnavailable;
    }
    ClientReceiveInteractionReceipt(Receipt);
}

void AMarburgumPlayerController::ServerRequestInteraction_Implementation(FGuid OperationId, AMarburgumInteractable* Target)
{
    UWorld* World = GetWorld();
    if (!World)
    {
        return;
    }
    if (!AdmitRequest(TEXT("interaction")))
    {
        return;
    }

    FMarburgumInteractionReceipt Receipt;
    if (UMarburgumAuthorityService* Authority = UMarburgumAuthorityService::Get(World))
    {
        Receipt = Authority->HandleInteraction(*this, OperationId, Target);
    }
    else
    {
        Receipt.OperationId = OperationId;
        Receipt.Outcome = EMarburgumRequestOutcome::Rejected;
        Receipt.Reason = EMarburgumInteractionReason::AuthorityUnavailable;
    }
    ClientReceiveInteractionReceipt(Receipt);
}

bool AMarburgumPlayerController::AdmitRequest(const TCHAR* What)
{
    // Bounded request rate: floods are dropped without a reliable reply for each one.
    const UWorld* World = GetWorld();
    const double Now = World ? World->GetTimeSeconds() : 0.0;
    if (Now - RequestWindowStartSeconds >= 1.0)
    {
        RequestWindowStartSeconds = Now;
        RequestsInWindow = 0;
    }
    if (++RequestsInWindow > MarburgumII::Gameplay::MaxRequestsPerSecond)
    {
        // One line for the first drop in a window: a flood must not become a flood of log lines either.
        if (RequestsInWindow == MarburgumII::Gameplay::MaxRequestsPerSecond + 1)
        {
            UE_LOG(LogMarburgumNet, Log, TEXT("%s role=server event=%s_dropped player=%d reason=rate"),
                MarburgumII::Gameplay::InteractLogPrefix, What, PlayerState ? PlayerState->GetPlayerId() : -1);
        }
        return false;
    }
    return true;
}

// ---- Vehicles (ADR-039) ----

AMarburgumVehicle* AMarburgumPlayerController::FindVehicleCandidate(FName& OutSeat) const
{
    OutSeat = NAME_None;
    const AMarburgumCharacter* Body = Cast<AMarburgumCharacter>(GetPawn());
    if (!Body || Body->GetSeatedVehicle())
    {
        return nullptr;
    }
    TArray<AMarburgumVehicle*> Cars;
    AMarburgumVehicle::GetAll(GetWorld(), Cars);
    AMarburgumVehicle* Best = nullptr;
    double BestDistance = TNumericLimits<double>::Max();
    for (AMarburgumVehicle* Car : Cars)
    {
        const FName Seat = Car->FindReachableSeat(Body->GetActorLocation());
        if (Seat.IsNone())
        {
            continue;
        }
        const double Distance = FVector::DistSquared(Car->GetDoorLocation(Seat), Body->GetActorLocation());
        if (Distance < BestDistance)
        {
            BestDistance = Distance;
            Best = Car;
            OutSeat = Seat;
        }
    }
    return Best;
}

bool AMarburgumPlayerController::IsVehicleRequestPending() const
{
    return FPlatformTime::Seconds() - VehicleRequestAt <= MarburgumII::Gameplay::ReceiptTimeoutSeconds;
}

void AMarburgumPlayerController::RequestEnterVehicle(AMarburgumVehicle* Vehicle, FName SeatId)
{
    if (IsLocalController() && Vehicle)
    {
        VehicleRequestAt = FPlatformTime::Seconds();
        ServerEnterVehicle(Vehicle, IdText(SeatId));
    }
}

void AMarburgumPlayerController::RequestExitVehicle()
{
    if (IsLocalController())
    {
        VehicleRequestAt = FPlatformTime::Seconds();
        ServerExitVehicle();
    }
}

void AMarburgumPlayerController::ServerEnterVehicle_Implementation(AMarburgumVehicle* Vehicle, const FString& SeatText)
{
    if (!AdmitRequest(TEXT("vehicle")))
    {
        return;
    }
    // Empty asks for the driver's seat. A seat this car does not have becomes one name no car uses, which
    // TryEnterAuthority refuses as no_seat with its usual log, rather than a new name per request (see KnownMission).
    const MarburgumII::Vehicles::FVehicleDefinition* Definition = Vehicle ? Vehicle->GetDefinition() : nullptr;
    const FName SeatId = SeatText.IsEmpty() ? NAME_None
        : Definition && MarburgumII::Vehicles::FindSeat(*Definition, SeatText) ? FName(*SeatText)
        : FName(TEXT("unknown_seat"));
    AMarburgumCharacter* Body = Cast<AMarburgumCharacter>(GetPawn());
    FName Reason = TEXT("no_vehicle");
    const bool bOk = Body && Vehicle && Vehicle->TryEnterAuthority(*Body, SeatId, Reason);
    if (!Body || !Vehicle)
    {
        UE_LOG(LogMarburgumNet, Log, TEXT("%s role=server event=enter_refused player=%d reason=%s"), MarburgumII::Vehicles::LogPrefix,
            PlayerState ? PlayerState->GetPlayerId() : -1, Body ? TEXT("no_vehicle") : TEXT("no_character"));
        Reason = Body ? Reason : FName(TEXT("no_character"));
    }
    ClientReceiveVehicleResult(bOk, TEXT("enter"), bOk ? NAME_None : Reason);
}

void AMarburgumPlayerController::ServerExitVehicle_Implementation()
{
    if (!AdmitRequest(TEXT("vehicle")))
    {
        return;
    }
    AMarburgumCharacter* Body = Cast<AMarburgumCharacter>(GetPawn());
    AMarburgumVehicle* Vehicle = Body ? Body->GetSeatedVehicle() : nullptr;
    FName Reason = TEXT("not_seated");
    const bool bOk = Vehicle && Vehicle->TryExitAuthority(*Body, Reason);
    ClientReceiveVehicleResult(bOk, TEXT("exit"), bOk ? NAME_None : Reason);
}

void AMarburgumPlayerController::RequestVehicleHorn()
{
    const AMarburgumCharacter* Body = Cast<AMarburgumCharacter>(GetPawn());
    if (IsLocalController() && !bTyping && Body && Body->IsDriving()) { ServerVehicleHorn(); }
}

void AMarburgumPlayerController::ServerVehicleHorn_Implementation()
{
    const AMarburgumCharacter* Body = Cast<AMarburgumCharacter>(GetPawn());
    if (AMarburgumVehicle* Vehicle = Body ? Body->GetSeatedVehicle() : nullptr)
    {
        Vehicle->TryHornAuthority(PlayerState);
    }
}

void AMarburgumPlayerController::ServerSetVehicleInput_Implementation(float Throttle, float Brake, float Steer, bool bHandbrake)
{
    // Identity comes from this connection's pawn, never the payload; only the driver's input counts.
    const AMarburgumCharacter* Body = Cast<AMarburgumCharacter>(GetPawn());
    if (AMarburgumVehicle* Vehicle = Body ? Body->GetSeatedVehicle() : nullptr)
    {
        Vehicle->SetDriverInputAuthority(PlayerState, Throttle, Brake, Steer, bHandbrake);
    }
}

void AMarburgumPlayerController::ClientReceiveVehicleResult_Implementation(bool bOk, FName Action, FName Reason)
{
    VehicleRequestAt = -1000.0;
    UE_LOG(LogMarburgumNet, Log, TEXT("%s role=client event=%s ok=%d reason=%s"), MarburgumII::Vehicles::LogPrefix, *Action.ToString(),
        bOk ? 1 : 0, Reason.IsNone() ? TEXT("-") : *Reason.ToString());
    OnVehicleResult.Broadcast(bOk, Action, Reason);
}

void AMarburgumPlayerController::ClientReceiveCombatResult_Implementation(const FMarburgumCombatResult& Result)
{
    UE_LOG(LogMarburgumNet, Log, TEXT("%s role=client event=result heavy=%d ok=%d reason=%s outcome=%s target=%s damage=%.1f target_vitality=%d"),
        MarburgumII::Combat::CombatLogPrefix, Result.bHeavy ? 1 : 0, Result.bOk ? 1 : 0, MarburgumII::Combat::WireWord(Result.Reason),
        MarburgumII::Combat::WireWord(Result.Outcome), Result.TargetId.IsNone() ? TEXT("-") : *Result.TargetId.ToString(),
        Result.Damage, Result.TargetVitality);
    OnCombatResult.Broadcast(Result);
}

void AMarburgumPlayerController::SetDrivingOverride(float Throttle, float Brake, float Steer, bool bHandbrake)
{
    bDrivingOverride = true;
    OverrideThrottle = Throttle;
    OverrideBrake = Brake;
    OverrideSteer = Steer;
    bOverrideHandbrake = bHandbrake;
}

void AMarburgumPlayerController::ClearDrivingOverride()
{
    bDrivingOverride = false;
}

void AMarburgumPlayerController::PlayerTick(float DeltaTime)
{
    Super::PlayerTick(DeltaTime);
    if (IsLocalController())
    {
        KeepServerViewWithSeat();
        UpdateDriving();
    }
}

void AMarburgumPlayerController::KeepServerViewWithSeat()
{
    // The server sends each player what is near their camera, which the client reports, but the engine
    // reports it only while the pawn's movement has input or velocity. A seated body's movement is off, so
    // the server's view stayed where the player got in: 150 m on, the player's own car stopped updating,
    // and getting out snapped the body and the car to where the server had driven them (ADR-056).
    const AMarburgumCharacter* Body = Cast<AMarburgumCharacter>(GetPawn());
    if (PlayerCameraManager && PlayerCameraManager->bUseClientSideCameraUpdates && Body && Body->GetSeatedVehicle())
    {
        PlayerCameraManager->bShouldSendClientSideCameraUpdate = true;
    }
}

void AMarburgumPlayerController::UpdateDriving()
{
    using namespace MarburgumII::Vehicles;
    const AMarburgumCharacter* Body = Cast<AMarburgumCharacter>(GetPawn());
    using namespace DriverInput;
    AMarburgumVehicle* Car = Body && Body->IsDriving() ? Body->GetSeatedVehicle() : nullptr;
    if (!Car)
    {
        LastInputCar.Reset();
        bConfirmDrivingNeutral = false;
        return;
    }
    const bool bFirst = LastInputCar.Get() != Car;
    LastInputCar = Car;
    FIntent Intent;
    if (bDrivingOverride)
    {
        Intent = { OverrideThrottle, OverrideBrake, OverrideSteer, bOverrideHandbrake };
    }
    else if (!bTyping)
    {
        const float Forward = (IsInputKeyDown(EKeys::W) ? 1.f : 0.f) - (IsInputKeyDown(EKeys::S) ? 1.f : 0.f);
        const float Steer = (IsInputKeyDown(EKeys::D) ? 1.f : 0.f) - (IsInputKeyDown(EKeys::A) ? 1.f : 0.f);
        // Sample raw pad values so the driving dead zone is not stacked with global axis settings.
        const auto Axis = [this](const FKey& Key) { return PlayerInput ? PlayerInput->GetRawKeyValue(Key) : 0.f; };
        Intent = Resolve(Forward, Steer, Axis(EKeys::Gamepad_RightTriggerAxis), Axis(EKeys::Gamepad_LeftTriggerAxis),
            Axis(EKeys::Gamepad_LeftX), Car->GetForwardSpeed(),
            IsInputKeyDown(EKeys::LeftShift) || IsInputKeyDown(EKeys::Gamepad_RightShoulder));
    }
    const FIntent Last = bFirst ? FIntent{} : FIntent{ SentThrottle, SentBrake, SentSteer, bSentHandbrake };
    const double Now = FPlatformTime::Seconds();
    if (!ShouldSend(Intent, Last, Now - SentAt, bFirst, bConfirmDrivingNeutral)) { return; }
    // One neutral repeat reduces the chance of a lost release on the unreliable RPC.
    bConfirmDrivingNeutral = Intent.IsNeutral() && !Last.IsNeutral();
    SentThrottle = Intent.Throttle;
    SentBrake = Intent.Brake;
    SentSteer = Intent.Steer;
    bSentHandbrake = Intent.bHandbrake;
    SentAt = Now;
    ServerSetVehicleInput(Intent.Throttle, Intent.Brake, Intent.Steer, Intent.bHandbrake);
}

void AMarburgumPlayerController::ClientReceiveInteractionReceipt_Implementation(const FMarburgumInteractionReceipt& Receipt)
{
    if (Receipt.OperationId == PendingOperationId)
    {
        PendingOperationId.Invalidate();
        PendingTarget.Reset();
    }
    OnInteractionReceipt.Broadcast(Receipt);
}

void AMarburgumPlayerController::RequestChatFocus()
{
    if (IsLocalController())
    {
        FMarburgumClientUiHooks::OnChatFocusRequested().Broadcast(this);
    }
}

void AMarburgumPlayerController::SendGeneralChat(const FString& Text)
{
    if (IsLocalController())
    {
        ServerSendChat(EMarburgumChatChannel::General, INDEX_NONE, Text);
    }
}

void AMarburgumPlayerController::SendPrivateChat(int32 RecipientPlayerId, const FString& Text)
{
    if (IsLocalController())
    {
        ServerSendChat(EMarburgumChatChannel::Private, RecipientPlayerId, Text);
    }
}

void AMarburgumPlayerController::SendSystemNotice(const FString& Notice)
{
    // Throttle negative acknowledgements too; malformed RPC floods must not
    // amplify into a reliable server-to-client reply for every bad request.
    const UWorld* World = GetWorld();
    if (World && World->GetTimeSeconds() - LastSystemNoticeAt < 1.0)
    {
        return;
    }
    LastSystemNoticeAt = World ? World->GetTimeSeconds() : LastSystemNoticeAt;
    FMarburgumChatMessage Message;
    Message.Channel = EMarburgumChatChannel::System;
    Message.Text = Notice;
    ClientReceiveChat(Message);
}

void AMarburgumPlayerController::ServerSendChat_Implementation(
    EMarburgumChatChannel Channel, int32 RecipientPlayerId, const FString& RawText)
{
    if (!HasAuthority() || !PlayerState || !GetWorld())
    {
        return;
    }

    if (Channel != EMarburgumChatChannel::General && Channel != EMarburgumChatChannel::Private)
    {
        SendSystemNotice(TEXT("Unknown chat channel."));
        return;
    }

    FString Text;
    if (!MarburgumII::Chat::SanitizeMessage(RawText, Text))
    {
        SendSystemNotice(TEXT("Messages must contain 1–240 characters, without line breaks."));
        return;
    }

    const double Now = GetWorld()->GetTimeSeconds();
    // Sliding window: do not reward frequent sender bursts at a fixed-window boundary.
    while (!AcceptedTimestamps.IsEmpty() && Now - AcceptedTimestamps[0] >= WindowSeconds)
    {
        AcceptedTimestamps.RemoveAt(0);
    }
    if (Now - LastAcceptedAt < MinimumSpacingSeconds ||
        AcceptedTimestamps.Num() >= MaxMessagesPerWindow)
    {
        SendSystemNotice(TEXT("You are sending messages too quickly."));
        return;
    }

    AMarburgumPlayerController* PrivateRecipient = nullptr;
    if (Channel == EMarburgumChatChannel::Private)
    {
        if (RecipientPlayerId == INDEX_NONE)
        {
            SendSystemNotice(TEXT("Choose a connected player's session ID."));
            return;
        }
        for (FConstPlayerControllerIterator It = GetWorld()->GetPlayerControllerIterator(); It; ++It)
        {
            AMarburgumPlayerController* Candidate = Cast<AMarburgumPlayerController>(It->Get());
            if (Candidate && Candidate->PlayerState &&
                Candidate->PlayerState->GetPlayerId() == RecipientPlayerId)
            {
                PrivateRecipient = Candidate;
                break;
            }
        }
        if (!PrivateRecipient)
        {
            SendSystemNotice(TEXT("That player is not connected to this server."));
            return;
        }
    }

    LastAcceptedAt = Now;
    AcceptedTimestamps.Add(Now);
    FMarburgumChatMessage Message;
    Message.Channel = Channel;
    Message.SenderPlayerId = PlayerState->GetPlayerId();
    Message.SenderName = PlayerState->GetPlayerName();
    if (Message.SenderName.IsEmpty())
    {
        Message.SenderName = FString::Printf(TEXT("Player %d"), Message.SenderPlayerId);
    }
    Message.RecipientPlayerId = Channel == EMarburgumChatChannel::Private
        ? RecipientPlayerId : INDEX_NONE;
    Message.Text = MoveTemp(Text);
    Message.SenderSequence = ++NextMessageSequence;

    if (Channel == EMarburgumChatChannel::Private)
    {
        // Unicast only: sender's echo and authorized recipient. No GameState history.
        ClientReceiveChat(Message);
        if (PrivateRecipient != this)
        {
            PrivateRecipient->ClientReceiveChat(Message);
        }
    }
    else
    {
        for (FConstPlayerControllerIterator It = GetWorld()->GetPlayerControllerIterator(); It; ++It)
        {
            if (AMarburgumPlayerController* Receiver = Cast<AMarburgumPlayerController>(It->Get()))
            {
                Receiver->ClientReceiveChat(Message);
            }
        }
    }

    // Avoid logging message bodies or private recipients' private content.
    UE_LOG(LogTemp, Log, TEXT("Marburgum chat accepted: channel=%d sender=%d sequence=%d"),
        static_cast<int32>(Channel), Message.SenderPlayerId, Message.SenderSequence);
}

void AMarburgumPlayerController::ClientReceiveChat_Implementation(const FMarburgumChatMessage& Message)
{
    RecentChat.Add(Message);
    if (RecentChat.Num() > MaxLocalMessages)
    {
        RecentChat.RemoveAt(0, RecentChat.Num() - MaxLocalMessages);
    }
    OnChatReceived.Broadcast(Message);
}

AMarburgumGameState* AMarburgumPlayerController::GetMarburgumGameState() const
{
    const UWorld* World = GetWorld();
    return World ? World->GetGameState<AMarburgumGameState>() : nullptr;
}

void AMarburgumPlayerController::ServerSubmitOperation_Implementation(FGuid OperationId)
{
    if (!AdmitRequest(TEXT("operation")))
    {
        return;
    }
    AMarburgumGameState* GameState = GetMarburgumGameState();
    const EMarburgumRequestOutcome Outcome = GameState
        ? GameState->CommitOperation(OperationId)
        : EMarburgumRequestOutcome::Rejected;

    UE_LOG(LogMarburgumNet, Log, TEXT("%s role=server event=operation player=%d op=%s outcome=%s applied_total=%d"),
        MarburgumII::Network::SmokeLogPrefix,
        PlayerState ? PlayerState->GetPlayerId() : -1,
        *OperationId.ToString(EGuidFormats::Digits),
        OutcomeName(Outcome),
        GameState ? GameState->AppliedRequestCount : -1);

    ClientReceiveRequestResult(OperationId, Outcome);
}

void AMarburgumPlayerController::ServerRequestContractVersion_Implementation(int32 RequestedVersion)
{
    if (!AdmitRequest(TEXT("contract_change")))
    {
        return;
    }
    // The contract version is server-defined; any client request to change it is refused.
    AMarburgumGameState* GameState = GetMarburgumGameState();
    if (GameState)
    {
        GameState->RecordRejectedRequest();
    }

    UE_LOG(LogMarburgumNet, Log, TEXT("%s role=server event=contract_change_refused player=%d requested=%d contract=%d rejected_total=%d"),
        MarburgumII::Network::SmokeLogPrefix,
        PlayerState ? PlayerState->GetPlayerId() : -1,
        RequestedVersion,
        GameState ? GameState->NetworkContractVersion : -1,
        GameState ? GameState->RejectedRequestCount : -1);

    ClientReceiveRequestResult(FGuid(), EMarburgumRequestOutcome::Rejected);
}

void AMarburgumPlayerController::ClientReceiveRequestResult_Implementation(FGuid OperationId, EMarburgumRequestOutcome Outcome)
{
    OnRequestResult.Broadcast(OperationId, Outcome);
}
