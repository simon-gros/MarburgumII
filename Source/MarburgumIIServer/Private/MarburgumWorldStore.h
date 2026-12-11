#pragma once

#include "CoreMinimal.h"
#include "MarburgumCharacterSheet.h"
#include "GenericPlatform/GenericPlatformFile.h"

/**
 * One committed operation, kept so a replayed operation id is answered without applying it again.
 * Kind is the effect's wire name (`item_granted`, `mission_started`, `stage_completed`); schema 1
 * receipts, which predate missions, load as `item_granted`.
 */
struct FMarburgumStoredReceipt
{
    FString Character;
    FString Kind;
    FString Interactable;
    FString Item;
    int32 Quantity = 0;
    FString Mission;
    FString Stage;
    /** Schema 4: further items handed over, the decision taken, money paid or spent and XP awarded. */
    TMap<FString, int32> Granted;
    FString Choice;
    FString Outcome;
    int64 MoneyDelta = 0;
    TMap<FString, int64> SkillXp;
    /** Schema 5 (ADR-060): the counter of a purchase or sale; Item and Quantity are the goods, MoneyDelta the price. */
    FString Shop;
    /** Schema 7 (ADR-085): the equipment slot an `item_equipped` or `item_unequipped` receipt names. */
    FString Slot;
    int64 Revision = 0;
    FString CommittedUtc;
};

/** One character's progress in one mission. */
struct FMarburgumStoredMission
{
    FString Stage;
    int64 StartedRevision = 0;
    /** Schema 4 (ADR-049): the final stage is done; Stage is the last one. Older documents are all under way. */
    bool bCompleted = false;
    FString Choice;
    FString Outcome;
    /** Story flags set by the mission's stages and choices, for later dialogue and missions to read. */
    TMap<FString, bool> Flags;
    bool bRewardPaid = false;
    /** Journal entry unlocked when the mission completed. */
    FString JournalEntry;
};

/** A character's saved condition (ADR-020). Absent from the record means a full, rested body. */
struct FMarburgumStoredCondition
{
    int32 Vitality = 100;
    int32 Stamina = 100;
    bool bWinded = false;
    /** Seconds a body with no vitality still had to wait when it was saved (ADR-032); 0 when alive. */
    int32 RecoverySeconds = 0;

    bool operator==(const FMarburgumStoredCondition& Other) const
    {
        return Vitality == Other.Vitality && Stamina == Other.Stamina && bWinded == Other.bWinded
            && RecoverySeconds == Other.RecoverySeconds;
    }
};

/** What loading had to normalize in a document's attributes and equipment (ADR-085); empty for a clean document. */
struct FMarburgumStoreMigration
{
    /** Characters whose attributes came (partly) from the legacy `wind` key. */
    TArray<FString> LegacyAliases;
    /** Characters with both `endurance` and `wind`, holding different values: `endurance` was kept. */
    TArray<FString> Conflicts;
    /** Characters whose attributes or equipment held values that were clamped, dropped or defaulted. */
    TArray<FString> Repaired;
    TArray<FString> Notes;

    bool IsEmpty() const { return LegacyAliases.IsEmpty() && Conflicts.IsEmpty() && Repaired.IsEmpty(); }
};

/** Durable authoritative world state for one map (schema `marburgumii.world_store` v7). */
struct FMarburgumWorldRecord
{
    int64 Revision = 0;
    /** Interactable id -> remaining stock. Absent ids still have their authored initial stock. */
    TMap<FString, int32> Stocks;
    /** Character key -> item id -> quantity. */
    TMap<FString, TMap<FString, int32>> Inventories;
    /** Character key -> mission id -> progress. */
    TMap<FString, TMap<FString, FMarburgumStoredMission>> Missions;
    /** Character key -> condition, for characters whose body is not full and rested. */
    TMap<FString, FMarburgumStoredCondition> Conditions;
    /** Schema 4 (ADR-047): character key -> skill id -> XP. Skills with no XP are absent. */
    TMap<FString, TMap<FString, int64>> Skills;
    /** Schema 4 (ADR-049): character key -> money. A character with none is absent. */
    TMap<FString, int64> Money;
    /** Schema 5 (ADR-060): shop id -> item -> copies left. Absent lines still hold the authored starting stock. */
    TMap<FString, TMap<FString, int32>> Shelves;
    /** Schema 5 (ADR-060): character key -> shops where it has made its first purchase (its Trading XP is paid). */
    TMap<FString, TArray<FString>> FirstPurchases;
    /** Schema 6 (ADR-081): character key -> photo subjects it has documented (its first-photograph XP is paid). */
    TMap<FString, TArray<FString>> Discoveries;
    /**
     * Schema 7 (ADR-085): character key -> Might, Endurance, Eye, Poise. A character with the default scores is absent;
     * written with canonical ids only (never `wind`).
     */
    TMap<FString, MarburgumII::CharacterSheet::FScores> Attributes;
    /**
     * Schema 7 (ADR-085): character key -> slot -> item worn or held there. An equipped item stays in the character's
     * inventory (custody does not move); each copy fills at most one slot. Empty slots and characters are absent.
     */
    TMap<FString, TMap<FString, FString>> Equipment;
    /** Operation id (32 hex digits) -> committed operation. */
    TMap<FString, FMarburgumStoredReceipt> Receipts;
};

/**
 * Development persistence adapter (ADR-014): one JSON document per map, replaced atomically on every
 * commit (write a temporary file, flush it to disk, rename it over the old one). A commit is applied
 * in memory only after the new document is durable, so a crash or a failed write never exposes state
 * that a restart would lose. Single-process and synchronous by design; not the production database.
 */
class FMarburgumWorldStore
{
public:
    explicit FMarburgumWorldStore(const FString& InPath) : Path(InPath) {}
    ~FMarburgumWorldStore();
    FMarburgumWorldStore(const FMarburgumWorldStore&) = delete;
    FMarburgumWorldStore& operator=(const FMarburgumWorldStore&) = delete;

    /**
     * Takes the store for this process first: <store>.lock, held until the store is destroyed. A second server on
     * the same path is refused (an error), instead of each silently overwriting the other's saves.
     * A missing file is an empty world. A present but unreadable file is an error, never overwritten.
     * Older documents load as-is (schema 1 has no missions, schema 2 no conditions, schema 3 no skills, money
     * or mission outcomes, schema 4 no shelves or first purchases, schema 5 no discoveries, schema 6 no attributes or
     * equipment) and the next commit rewrites them at the current schema. Attributes are normalized as they load (a legacy
     * `wind` becomes `endurance`; MarburgumCharacterSheet.h) and equipment naming an unknown slot or an item that does not
     * fit it is dropped; GetMigration() says what that changed.
     */
    bool Load(FString& OutError);

    /** Schema version of the loaded document; 0 for a new world. */
    int32 GetLoadedSchema() const { return LoadedSchema; }

    /** What loading normalized; empty when the document needed nothing (ADR-085). */
    const FMarburgumStoreMigration& GetMigration() const { return Migration; }

    /** Make Next durable, then adopt it. On failure the previous record stays current. */
    bool Commit(const FMarburgumWorldRecord& Next, FString& OutError);

    const FMarburgumWorldRecord& Get() const { return Record; }
    const FString& GetPath() const { return Path; }

    /**
     * Test-only (-MB2StoreFaultInjection): while <store>.fail holds a positive count, that many
     * commits fail as if the disk write had failed. Used to prove a failed write changes nothing.
     */
    void EnableFaultInjection() { bFaultInjection = true; }

private:
    bool ConsumeInjectedFault() const;
    bool AcquireLock(FString& OutError);
    void ReleaseLock();

    static FString Serialize(const FMarburgumWorldRecord& Source);
    static bool Deserialize(const FString& Text, FMarburgumWorldRecord& Out, int32& OutSchema, FString& OutError,
        FMarburgumStoreMigration& OutMigration);

    FString Path;
    FMarburgumWorldRecord Record;
    int32 LoadedSchema = 0;
    FMarburgumStoreMigration Migration;
    bool bFaultInjection = false;
#if PLATFORM_UNIX
    int LockDescriptor = -1;
#else
    TUniquePtr<class IFileHandle> LockHandle;
#endif
};
