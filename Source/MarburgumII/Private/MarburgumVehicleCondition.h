#pragma once

#include "CoreMinimal.h"

/**
 * What a car has lost, the way San Andreas keeps it (REA findings ┬º14): health out of 1000, and a few
 * parts that are intact, dented, loose or gone. Nothing deforms. The server owns the state
 * (MarburgumVehicleDamage.h); the snapshot carries it, and clients only draw it.
 */
namespace MarburgumII::VehicleCondition
{
	inline constexpr double MaxHealth = 1000.0;
	/** Below this the engine smokes (SA: 650). */
	inline constexpr double SmokeBelowHealth = 650.0;
	/** Below this the car is on fire, and blows up FuseSeconds later (SA: 250, 5 s). */
	inline constexpr double FireBelowHealth = 250.0;
	inline constexpr double FuseSeconds = 5.0;

	/** SA's six "doors": bonnet, boot and the four side doors. The order is the wire order. */
	enum class EOpening : uint8
	{
		Bonnet,
		Boot,
		DoorFrontLeft,
		DoorFrontRight,
		DoorRearLeft,
		DoorRearRight,
		Count
	};

	enum class EOpeningState : uint8
	{
		Shut,
		Open,
		Damaged,
		/** Damaged and hanging free on its hinge. */
		Swinging,
		Gone
	};

	/** The panels a Marburgum car can lose. SA's front wings have no part of their own here. */
	enum class EPanel : uint8
	{
		FrontBumper,
		RearBumper,
		Windscreen,
		Count
	};

	enum class EPanelState : uint8
	{
		Intact,
		Dented,
		/** Torn loose at one end. */
		Hanging,
		Gone
	};

	/** One bit each in FParts::BrokenLights. */
	enum class ELight : uint8
	{
		FrontLeft,
		FrontRight,
		RearLeft,
		RearRight,
		Count
	};

	/** Wheels in the catalogue's order: front-left, front-right, rear-left, rear-right. */
	enum class ETyreState : uint8
	{
		Inflated,
		Flat,
		Off
	};

	inline constexpr int32 OpeningCount = static_cast<int32>(EOpening::Count);
	inline constexpr int32 PanelCount = static_cast<int32>(EPanel::Count);
	inline constexpr int32 LightCount = static_cast<int32>(ELight::Count);
	inline constexpr int32 TyreCount = 4;

	struct FParts
	{
		EOpeningState Openings[OpeningCount] = {};
		EPanelState Panels[PanelCount] = {};
		uint8 BrokenLights = 0;
		ETyreState Tyres[TyreCount] = {};

		EOpeningState Opening(EOpening Which) const { return Openings[static_cast<int32>(Which)]; }
		EPanelState Panel(EPanel Which) const { return Panels[static_cast<int32>(Which)]; }
		bool IsLightBroken(ELight Which) const { return (BrokenLights >> static_cast<int32>(Which)) & 1; }

		bool IsPristine() const;
		bool operator==(const FParts& Other) const;
		bool operator!=(const FParts& Other) const { return !(*this == Other); }
	};

	/**
	 * Seventeen digits: the six openings, the three panels, the four lights (1 broken) and the four
	 * tyres, in enum order. An untouched car encodes as "" and the snapshot leaves the field out.
	 */
	FString Encode(const FParts& Parts);
	/** False, leaving Out alone, for anything but "" or seventeen digits within range. */
	bool Decode(const FString& Text, FParts& Out);

	/** How many colours a body shop sprays (the snapshot's `paint` is an index into them). */
	inline constexpr int32 PaintCount = 12;
	/**
	 * A body shop colour, sRGB: the ordinary range of a 1990s Yugoslav street (Zastava red, cream, sky
	 * blue, bottle green...). Out of range is a mid grey.
	 */
	FColor PaintColour(int32 Index);
}
