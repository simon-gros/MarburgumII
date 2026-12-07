#include "MarburgumVehicleCondition.h"

namespace MarburgumII::VehicleCondition
{
	namespace
	{
		constexpr int32 EncodedLength = OpeningCount + PanelCount + LightCount + TyreCount;

		bool Digit(const TCHAR Character, const int32 Max, uint8& Out)
		{
			if (Character < TEXT('0') || Character > TEXT('0') + Max)
			{
				return false;
			}
			Out = static_cast<uint8>(Character - TEXT('0'));
			return true;
		}
	}

	bool FParts::IsPristine() const
	{
		return *this == FParts();
	}

	bool FParts::operator==(const FParts& Other) const
	{
		for (int32 Index = 0; Index < OpeningCount; ++Index)
		{
			if (Openings[Index] != Other.Openings[Index])
			{
				return false;
			}
		}
		for (int32 Index = 0; Index < PanelCount; ++Index)
		{
			if (Panels[Index] != Other.Panels[Index])
			{
				return false;
			}
		}
		for (int32 Index = 0; Index < TyreCount; ++Index)
		{
			if (Tyres[Index] != Other.Tyres[Index])
			{
				return false;
			}
		}
		return BrokenLights == Other.BrokenLights;
	}

	FString Encode(const FParts& Parts)
	{
		if (Parts.IsPristine())
		{
			return FString();
		}
		FString Text;
		Text.Reserve(EncodedLength);
		for (const EOpeningState State : Parts.Openings)
		{
			Text.AppendChar(static_cast<TCHAR>(TEXT('0') + static_cast<int32>(State)));
		}
		for (const EPanelState State : Parts.Panels)
		{
			Text.AppendChar(static_cast<TCHAR>(TEXT('0') + static_cast<int32>(State)));
		}
		for (int32 Light = 0; Light < LightCount; ++Light)
		{
			Text.AppendChar(static_cast<TCHAR>(TEXT('0') + ((Parts.BrokenLights >> Light) & 1)));
		}
		for (const ETyreState State : Parts.Tyres)
		{
			Text.AppendChar(static_cast<TCHAR>(TEXT('0') + static_cast<int32>(State)));
		}
		return Text;
	}

	bool Decode(const FString& Text, FParts& Out)
	{
		if (Text.IsEmpty())
		{
			Out = FParts();
			return true;
		}
		if (Text.Len() != EncodedLength)
		{
			return false;
		}
		FParts Parts;
		int32 At = 0;
		uint8 Value = 0;
		for (int32 Index = 0; Index < OpeningCount; ++Index)
		{
			if (!Digit(Text[At++], static_cast<int32>(EOpeningState::Gone), Value))
			{
				return false;
			}
			Parts.Openings[Index] = static_cast<EOpeningState>(Value);
		}
		for (int32 Index = 0; Index < PanelCount; ++Index)
		{
			if (!Digit(Text[At++], static_cast<int32>(EPanelState::Gone), Value))
			{
				return false;
			}
			Parts.Panels[Index] = static_cast<EPanelState>(Value);
		}
		for (int32 Light = 0; Light < LightCount; ++Light)
		{
			if (!Digit(Text[At++], 1, Value))
			{
				return false;
			}
			Parts.BrokenLights |= static_cast<uint8>(Value << Light);
		}
		for (int32 Index = 0; Index < TyreCount; ++Index)
		{
			if (!Digit(Text[At++], static_cast<int32>(ETyreState::Off), Value))
			{
				return false;
			}
			Parts.Tyres[Index] = static_cast<ETyreState>(Value);
		}
		Out = Parts;
		return true;
	}

	FColor PaintColour(const int32 Index)
	{
		static const FColor Palette[PaintCount] = {
			FColor(0xB0, 0x20, 0x1C), // Zastava red
			FColor(0xE8, 0xE6, 0xDF), // white
			FColor(0xD8, 0xC9, 0xA3), // cream
			FColor(0x6E, 0x9C, 0xC8), // sky blue
			FColor(0x1F, 0x2E, 0x52), // navy
			FColor(0x1E, 0x4D, 0x32), // bottle green
			FColor(0xC9, 0x8F, 0x2A), // ochre
			FColor(0x5A, 0x3A, 0x26), // brown
			FColor(0xA9, 0xAD, 0xB0), // silver
			FColor(0x14, 0x14, 0x14), // black
			FColor(0xD0, 0x60, 0x2A), // orange
			FColor(0x6B, 0x1E, 0x22), // wine
		};
		return Index >= 0 && Index < PaintCount ? Palette[Index] : FColor(0x80, 0x80, 0x80);
	}
}
