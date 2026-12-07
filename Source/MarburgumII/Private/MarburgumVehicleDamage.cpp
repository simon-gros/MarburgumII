#include "MarburgumVehicleDamage.h"

namespace MarburgumII::VehicleDamage
{
	using namespace VehicleCondition;

	namespace
	{
		/**
		 * SA's damage manager: a part is touched only when the crash intensity x 4 x its factor passes
		 * 150, intensity being SA's impulse (mass x metres per 1/50 s). Factors as read from the exe.
		 */
		constexpr double PartThreshold = 150.0;
		constexpr double BumperFactor = 2.5;
		constexpr double DoorFactor = 3.2;
		constexpr double BonnetFactor = 1.4;
		constexpr double BootFactor = 2.5;
		constexpr double PanelFactor = 2.8;
		/** The windscreen takes a further 0.6. */
		constexpr double WindscreenFactor = PanelFactor * 0.6;

		/** Where on the body a contact counts as the front or rear (fraction of the half-length). */
		constexpr double EndFraction = 0.5;
		/** A side blow this far forward lands on the wing, which only the headlamp behind it shows. */
		constexpr double WingFraction = 0.3;
		/** A change pointing this much up or down came from above (the roof) or below (the floor). */
		constexpr double VerticalFraction = 0.7;

		double Share(const EWho Who)
		{
			switch (Who)
			{
			case EWho::Player:
				return 0.5;
			case EWho::RammedByPlayer:
				return 2.0 / 3.0;
			default:
				return 0.25;
			}
		}

		/** Health falls; a crash or blast alone holds it at 1 (SA), and the fire does the rest. */
		double TakeHealth(FState& State, const double Loss)
		{
			const double Before = State.Health;
			State.Health = Before - FMath::Max(0.0, Loss);
			if (State.Health <= 0.0)
			{
				State.Health = Before > 0.0 ? 1.0 : 0.0;
			}
			return Before - State.Health;
		}

		bool CatchFire(FState& State)
		{
			if (State.IsBurning() || State.Health >= FireBelowHealth)
			{
				return false;
			}
			State.BurningSeconds = 0.0;
			return true;
		}

		/** The obstacle lies opposite the change: put the contact where that ray leaves the body's outline. */
		FVector EstimateContact(const FVector& Away, const FBody& Body)
		{
			const FVector2D Toward(-Away.X, -Away.Y);
			const double Reach = FMath::Max(
				FMath::Abs(Toward.X) / FMath::Max(Body.HalfLengthCm, 1.0),
				FMath::Abs(Toward.Y) / FMath::Max(Body.HalfWidthCm, 1.0));
			if (Reach <= KINDA_SMALL_NUMBER)
			{
				return FVector::ZeroVector;
			}
			return FVector(Toward.X / Reach, Toward.Y / Reach, 0.0);
		}

		struct FCrashParts
		{
			FState& State;
			double NowSeconds;
			FRandomRange Random;
			FOutcome& Out;

			bool Ready(const double StagedAt) const
			{
				return NowSeconds - StagedAt >= PartStageSeconds;
			}

			void Panel(const EPanel Which)
			{
				const int32 Index = static_cast<int32>(Which);
				EPanelState& Part = State.Parts.Panels[Index];
				if (Part == EPanelState::Gone || !Ready(State.PanelStagedAt[Index]))
				{
					return;
				}
				State.PanelStagedAt[Index] = NowSeconds;
				if (Part == EPanelState::Hanging)
				{
					// the last step is a chance per crash: 1 in 8, the windscreen 1 in 2
					const int32 Odds = Which == EPanel::Windscreen ? 1 : 7;
					if (Random(0, Odds) != 0)
					{
						return;
					}
				}
				Part = static_cast<EPanelState>(static_cast<uint8>(Part) + 1);
				Out.bPartsChanged = true;
			}

			void Opening(const EOpening Which)
			{
				const int32 Index = static_cast<int32>(Which);
				EOpeningState& Part = State.Parts.Openings[Index];
				if (Part == EOpeningState::Gone || !Ready(State.OpeningStagedAt[Index]))
				{
					return;
				}
				State.OpeningStagedAt[Index] = NowSeconds;
				switch (Part)
				{
				case EOpeningState::Shut:
				case EOpeningState::Open:
					Part = EOpeningState::Damaged;
					break;
				case EOpeningState::Damaged:
					Part = EOpeningState::Swinging;
					break;
				default:
					if (Random(0, 7) != 0)
					{
						return;
					}
					Part = EOpeningState::Gone;
					break;
				}
				Out.bPartsChanged = true;
			}

			void Light(const ELight Which)
			{
				const uint8 Bit = static_cast<uint8>(1 << static_cast<int32>(Which));
				if ((State.Parts.BrokenLights & Bit) == 0)
				{
					State.Parts.BrokenLights |= Bit;
					Out.bPartsChanged = true;
					Out.bLightBroken = true;
				}
			}
		};
	}

	FState::FState()
	{
		for (double& At : OpeningStagedAt)
		{
			At = TNumericLimits<double>::Lowest();
		}
		for (double& At : PanelStagedAt)
		{
			At = TNumericLimits<double>::Lowest();
		}
	}

	bool FState::IsPristine() const
	{
		return Health >= MaxHealth && Parts.IsPristine() && !IsBurning() && !bWrecked && Paint < 0;
	}

	double HealthLoss(const double DeltaMetresPerSecond, const double CollisionDamage, const EWho Who)
	{
		if (!FMath::IsFinite(DeltaMetresPerSecond) || !FMath::IsFinite(CollisionDamage))
		{
			return 0.0;
		}
		return FMath::Max(0.0, CollisionDamage * Share(Who) * (24.0 * DeltaMetresPerSecond - 20.0));
	}

	FOutcome ApplyCrash(FState& State, const FBody& Body, const FCrash& Crash, const double NowSeconds,
		const FRandomRange Random)
	{
		FOutcome Out;
		const FVector Change = Crash.DeltaVelocityLocalCmPerSecond;
		const double Speed = Change.Size() / 100.0;
		if (State.bWrecked || Change.ContainsNaN() || !(Speed > CrashGateMetresPerSecond))
		{
			return Out;
		}
		Out.bCounted = true;
		Out.HealthLost = TakeHealth(State, HealthLoss(Speed, Body.CollisionDamage, Crash.Who));
		if (!Crash.Rammer.IsEmpty())
		{
			State.LastRammer = Crash.Rammer;
		}
		Out.bCaughtFire = CatchFire(State);

		const FVector Away = Change.GetSafeNormal();
		if (Away.Z > VerticalFraction)
		{
			return Out; // struck from below: the floor has nothing to lose
		}
		const double Intensity = Body.MassKg * Speed / 50.0;
		auto Reaches = [Intensity](const double Factor) { return Intensity * 4.0 * Factor > PartThreshold; };
		FCrashParts Parts{State, NowSeconds, Random, Out};
		if (Away.Z < -VerticalFraction)
		{
			// struck from above (on its roof, or something fell on it): the glass goes
			if (Reaches(WindscreenFactor))
			{
				Parts.Panel(EPanel::Windscreen);
			}
			return Out;
		}

		const FVector Contact = Crash.bHasContact && !Crash.ContactLocalCm.ContainsNaN()
			? Crash.ContactLocalCm
			: EstimateContact(Away, Body);
		const double Along = Contact.X / FMath::Max(Body.HalfLengthCm, 1.0);
		const double Across = Contact.Y / FMath::Max(Body.HalfWidthCm, 1.0);
		const bool bRight = Across > 0.0;
		const bool bSideways = FMath::Abs(Away.Y) > 0.5;

		if (Along > EndFraction)
		{
			// the front bumper takes every front blow, and the parts behind it the big ones
			if (Reaches(BumperFactor))
			{
				Parts.Panel(EPanel::FrontBumper);
			}
			const EPanelState Bumper = State.Parts.Panel(EPanel::FrontBumper);
			const bool bWing = FMath::Abs(Across) > 0.7
				|| (FMath::Abs(Across) > 0.5 && bSideways && Speed > RearDoorBehindBumperMetresPerSecond);
			if (bWing && Reaches(PanelFactor))
			{
				Parts.Light(bRight ? ELight::FrontRight : ELight::FrontLeft);
			}
			if (Bumper >= EPanelState::Dented && Speed > BonnetBehindBumperMetresPerSecond && Reaches(BonnetFactor))
			{
				Parts.Opening(EOpening::Bonnet);
			}
			if (Bumper >= EPanelState::Hanging && Speed > WindscreenBehindBumperMetresPerSecond
				&& Reaches(WindscreenFactor))
			{
				Parts.Panel(EPanel::Windscreen);
			}
		}
		else if (Along < -EndFraction)
		{
			if (Reaches(BumperFactor))
			{
				Parts.Panel(EPanel::RearBumper);
				if (FMath::Abs(Across) > 0.4)
				{
					Parts.Light(bRight ? ELight::RearRight : ELight::RearLeft);
				}
			}
			if (Body.bRearDoors && FMath::Abs(Across) > 0.1 && Speed > RearDoorBehindBumperMetresPerSecond
				&& Reaches(DoorFactor))
			{
				Parts.Opening(bRight ? EOpening::DoorRearRight : EOpening::DoorRearLeft);
			}
			// the boot behind it, while the bumper still holds
			if (State.Parts.Panel(EPanel::RearBumper) <= EPanelState::Dented && Reaches(BootFactor))
			{
				Parts.Opening(EOpening::Boot);
			}
		}
		else if (Along > WingFraction)
		{
			if (Reaches(PanelFactor))
			{
				Parts.Light(bRight ? ELight::FrontRight : ELight::FrontLeft);
			}
		}
		else if (Reaches(DoorFactor))
		{
			const bool bRear = Body.bRearDoors && Along < 0.0;
			Parts.Opening(bRear
				? (bRight ? EOpening::DoorRearRight : EOpening::DoorRearLeft)
				: (bRight ? EOpening::DoorFrontRight : EOpening::DoorFrontLeft));
		}
		return Out;
	}

	FOutcome ApplyBlast(FState& State, const double DistanceCm, const FString& Cause)
	{
		FOutcome Out;
		if (State.bWrecked || !FMath::IsFinite(DistanceCm) || DistanceCm >= BlastRadiusCm)
		{
			return Out;
		}
		const double Near = 1.0 - FMath::Max(0.0, DistanceCm) / BlastRadiusCm;
		Out.bCounted = true;
		Out.HealthLost = TakeHealth(State, BlastHealthLoss * Near);
		if (!Cause.IsEmpty())
		{
			State.LastRammer = Cause;
		}
		Out.bCaughtFire = CatchFire(State);
		return Out;
	}

	FStep Step(FState& State, const double DeltaSeconds, const bool bUpsideDown, const FRandomRange Random)
	{
		FStep Out;
		if (!FMath::IsFinite(DeltaSeconds) || DeltaSeconds <= 0.0)
		{
			return Out;
		}
		if (State.bWrecked)
		{
			if (State.IsBurning())
			{
				State.BurningSeconds += DeltaSeconds;
				if (State.BurningSeconds >= WreckBurnSeconds)
				{
					State.BurningSeconds = -1.0;
				}
			}
			return Out;
		}
		if (bUpsideDown)
		{
			State.Health = FMath::Max(0.0, State.Health - FlippedLossPerSecond * DeltaSeconds);
		}
		if (State.IsBurning())
		{
			State.BurningSeconds += DeltaSeconds;
			if (State.BurningSeconds >= FuseSeconds)
			{
				Wreck(State, Random);
				Out.bExploded = true;
			}
		}
		else
		{
			Out.bCaughtFire = CatchFire(State);
		}
		return Out;
	}

	void Wreck(FState& State, const FRandomRange Random)
	{
		State.Health = 0.0;
		State.bWrecked = true;
		State.BurningSeconds = 0.0;
		for (EOpeningState& Part : State.Parts.Openings)
		{
			Part = EOpeningState::Gone;
		}
		State.Parts.Tyres[Random(0, TyreCount - 1)] = ETyreState::Off;
		// SA works the bumpers loose three times over, and only a lucky one comes off
		for (int32 Round = 0; Round < 3; ++Round)
		{
			for (const EPanel Which : {EPanel::FrontBumper, EPanel::RearBumper})
			{
				EPanelState& Part = State.Parts.Panels[static_cast<int32>(Which)];
				if (Part < EPanelState::Hanging)
				{
					Part = static_cast<EPanelState>(static_cast<uint8>(Part) + 1);
				}
				else if (Part == EPanelState::Hanging && Random(0, 7) == 0)
				{
					Part = EPanelState::Gone;
				}
			}
		}
		State.Parts.BrokenLights = (1 << LightCount) - 1;
	}

	void Repair(FState& State)
	{
		const int32 Paint = State.Paint;
		const FString Rammer = State.LastRammer;
		State = FState();
		State.Paint = Paint;
		State.LastRammer = Rammer;
	}

	double TyreGrip(const FState& State, const int32 WheelIndex)
	{
		if (WheelIndex < 0 || WheelIndex >= TyreCount)
		{
			return 1.0;
		}
		switch (State.Parts.Tyres[WheelIndex])
		{
		case ETyreState::Flat:
			return 0.5;
		case ETyreState::Off:
			return 0.25;
		default:
			return 1.0;
		}
	}
}
