#pragma once

#include "CoreMinimal.h"
#include "MarburgumVehicleCondition.h"

/**
 * Car damage, after San Andreas's crash handler and damage manager (REA findings ┬º14, read from the
 * executable; the numbers below are SA's unless a comment says otherwise).
 *
 * A crash is the velocity change in one physics step that the car's own forces do not explain. Its
 * size picks the health lost, its contact point the part, and each part moves one stage per crash.
 * SA counts crash impulse in mass x metres per 1/50 s, and the rules divide the mass out again, so
 * here they are all written in the velocity change itself (m/s).
 */
namespace MarburgumII::VehicleDamage
{
	/** Smaller changes do nothing: SA's gate is an impulse of mass/60 per 1/50 s. */
	inline constexpr double CrashGateMetresPerSecond = 50.0 / 60.0;
	/** handling.cfg's collision damage multiplier for a catalogue car that names none (SA's are 0.2-1). */
	inline constexpr double DefaultCollisionDamage = 0.5;
	/** An upside-down car loses this much a second until it burns (SA: 4 per 1/50 s). */
	inline constexpr double FlippedLossPerSecond = 200.0;
	/**
	 * Not SA: a car rolling over is not "upside down" yet. It has to be all but stopped on its roof,
	 * so a roll it lands from does not cost it a quarter of its health.
	 */
	inline constexpr double FlippedMaxSpeedCmPerSecond = 300.0;
	/**
	 * Not SA: a crash can take a few physics steps to resolve here, where SA's took one frame. A part
	 * moves at most one stage this often, so one crash is one stage.
	 */
	inline constexpr double PartStageSeconds = 0.3;

	/** Bigger crashes reach parts behind the one struck (SA's 0.3, 0.2 and 0.35 of the mass per 1/50 s). */
	inline constexpr double BonnetBehindBumperMetresPerSecond = 15.0;
	inline constexpr double WindscreenBehindBumperMetresPerSecond = 10.0;
	inline constexpr double RearDoorBehindBumperMetresPerSecond = 17.5;

	/** A burning car's blast. Not SA's numbers (its explosion code is a separate system). */
	inline constexpr double BlastRadiusCm = 800.0;
	/** Health a car at the centre of a blast loses; nothing at the edge. Neighbours catch fire in turn. */
	inline constexpr double BlastHealthLoss = 900.0;
	/** Vitality a person at the centre of a blast loses. */
	inline constexpr double BlastVitalityLoss = 120.0;
	/** The wreck is thrown up this fast. */
	inline constexpr double BlastLiftCmPerSecond = 650.0;
	/** Not SA's number: how long a wreck goes on burning after its blast. */
	inline constexpr double WreckBurnSeconds = 20.0;

	/** Whose crash it is, for SA's share of the impact that reaches the health. */
	enum class EWho : uint8
	{
		/** A car nobody plays, struck by anything but a player's car: 1/4. */
		Npc,
		/** A car a player drives: 1/2. */
		Player,
		/** A car nobody plays, struck by a player's car: 2/3. */
		RammedByPlayer
	};

	struct FState
	{
		double Health = VehicleCondition::MaxHealth;
		VehicleCondition::FParts Parts;
		/** Seconds it has been on fire; negative while it is not. */
		double BurningSeconds = -1.0;
		bool bWrecked = false;
		/** Index into the paint palette a body shop last sprayed; negative for the car's own colour. */
		int32 Paint = -1;
		/** The last player whose car hit this one (for the police, and for who blew it up). */
		FString LastRammer;

		/** When each part last moved a stage, in the caller's clock (seconds). */
		double OpeningStagedAt[VehicleCondition::OpeningCount];
		double PanelStagedAt[VehicleCondition::PanelCount];

		FState();
		bool IsBurning() const { return BurningSeconds >= 0.0; }
		/** Nothing to draw: full health, every part as it left the factory, its own paint. */
		bool IsPristine() const;
	};

	/** What the rules need of the car's catalogue entry. */
	struct FBody
	{
		double MassKg = 1000.0;
		double HalfLengthCm = 200.0;
		double HalfWidthCm = 85.0;
		/** A car without rear doors takes side blows to the rear on its front door. */
		bool bRearDoors = true;
		double CollisionDamage = DefaultCollisionDamage;
	};

	struct FCrash
	{
		/**
		 * The velocity change our own forces do not explain, in the car's frame: X forward, Y right,
		 * Z up, Unreal cm/s. It points away from whatever the car struck.
		 */
		FVector DeltaVelocityLocalCmPerSecond = FVector::ZeroVector;
		/** Where it was struck, in the car's frame (cm from its origin). Estimated from the change when not set. */
		bool bHasContact = false;
		FVector ContactLocalCm = FVector::ZeroVector;
		EWho Who = EWho::Npc;
		/** The player driving the other car, if one did. */
		FString Rammer;
	};

	struct FOutcome
	{
		/** Whether the crash counted at all. */
		bool bCounted = false;
		double HealthLost = 0.0;
		bool bPartsChanged = false;
		bool bLightBroken = false;
		bool bCaughtFire = false;
	};

	struct FStep
	{
		bool bCaughtFire = false;
		bool bExploded = false;
	};

	/** The few random draws the rules make: inclusive, like IMarburgumWorldAdapter::RandomRange. */
	using FRandomRange = TFunctionRef<int32(int32 MinInclusive, int32 MaxInclusive)>;

	/** SA's crash health loss for a change of DeltaMetresPerSecond: CollisionDamage x share x (24 dv - 20). */
	double HealthLoss(double DeltaMetresPerSecond, double CollisionDamage, EWho Who);

	/**
	 * One crash. Below the gate, or on a wreck, nothing happens. Otherwise health goes down, but a
	 * crash alone never finishes a car: it is held at 1, and from below 250 the fire does the rest.
	 */
	FOutcome ApplyCrash(FState& State, const FBody& Body, const FCrash& Crash, double NowSeconds,
		FRandomRange Random);

	/** A blast that far from the car's centre: health loss falling to nothing at BlastRadiusCm. */
	FOutcome ApplyBlast(FState& State, double DistanceCm, const FString& Cause);

	/**
	 * Time passing: an upside-down car loses health, a car below 250 catches fire, and one that has
	 * burned FuseSeconds blows up (Wreck).
	 */
	FStep Step(FState& State, double DeltaSeconds, bool bUpsideDown, FRandomRange Random);

	/** What a blast leaves: no health, every opening gone, usually a wheel off, the lights out. */
	void Wreck(FState& State, FRandomRange Random);

	/** SA's repair: everything back as it was, fire out. Paint and the rammer are the caller's business. */
	void Repair(FState& State);

	/** A flat tyre grips half as well (SA); a missing wheel is the rim on the road. */
	double TyreGrip(const FState& State, int32 WheelIndex);
}
