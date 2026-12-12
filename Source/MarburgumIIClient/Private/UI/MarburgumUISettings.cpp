#include "UI/MarburgumUISettings.h"

#include "AudioDevice.h"
#include "Engine/Engine.h"
#include "Engine/World.h"
#include "Framework/Application/SlateApplication.h"
#include "HAL/IConsoleManager.h"
#include "Internationalization/Culture.h"
#include "Internationalization/Internationalization.h"
#include "Misc/CommandLine.h"
#include "Misc/Parse.h"
#include "UI/MarburgumUITheme.h"

UMarburgumUISettings& UMarburgumUISettings::Get()
{
    UMarburgumUISettings* Settings = GetMutableDefault<UMarburgumUISettings>();
    Settings->Sanitize();
    return *Settings;
}

float UMarburgumUISettings::TextScale() const
{
    return TextSize <= 0 ? 1.f : TextSize == 1 ? 1.12f : 1.25f;
}

bool UMarburgumUISettings::IsSlovene() const
{
    if (!Language.IsEmpty())
    {
        return Language == TEXT("sl");
    }
    return FInternationalization::Get().GetCurrentLanguage()->GetTwoLetterISOLanguageName() == TEXT("sl");
}

float UMarburgumUISettings::NotificationTimeScale() const
{
    return NotificationTime <= 0 ? 0.7f : NotificationTime == 1 ? 1.f : 1.6f;
}

float UMarburgumUISettings::MotionBlurAmount() const
{
    return MotionBlur <= 0 ? 0.f : MotionBlur == 1 ? 0.2f : 0.5f;
}

void UMarburgumUISettings::Sanitize()
{
    MotionBlur = FMath::Clamp(MotionBlur, 0, 2);
    InterfaceScale = FMath::IsFinite(InterfaceScale) ? FMath::Clamp(InterfaceScale, MinInterfaceScale, MaxInterfaceScale) : 1.f;
    TextSize = FMath::Clamp(TextSize, 0, 2);
    HudOpacity = FMath::IsFinite(HudOpacity) ? FMath::Clamp(HudOpacity, 0.4f, 1.f) : 1.f;
    ConditionDisplay = FMath::Clamp(ConditionDisplay, 0, 1);
    NotificationTime = FMath::Clamp(NotificationTime, 0, 2);
    MasterVolume = FMath::IsFinite(MasterVolume) ? FMath::Clamp(MasterVolume, 0.f, 1.f) : 1.f;
    if (Language != TEXT("en") && Language != TEXT("sl"))
    {
        Language.Empty();
    }
}

void UMarburgumUISettings::Persist()
{
    Sanitize();
    SaveConfig();
}

void UMarburgumUISettings::ResetToDefaults()
{
    InterfaceScale = 1.f;
    TextSize = 0;
    bHighContrast = false;
    bReducedMotion = false;
    HudOpacity = 1.f;
    ConditionDisplay = 0;
    NotificationTime = 1;
    bChatTimestamps = true;
    MasterVolume = 1.f;
    MotionBlur = 0;
    Language.Empty();
}

float UMarburgumUISettings::EffectiveInterfaceScale() const
{
    float Override = 0.f;
    if (FParse::Value(FCommandLine::Get(), TEXT("MB2UIScale="), Override) && Override > 0.f)
    {
        return FMath::Clamp(Override, 0.5f, 3.f);
    }
    return InterfaceScale;
}

bool UMarburgumUISettings::ApplyToRuntime(UWorld* World) const
{
    if (FSlateApplication::IsInitialized())
    {
        FSlateApplication::Get().SetApplicationScale(EffectiveInterfaceScale());
    }
    if (GEngine)
    {
        FAudioDeviceHandle Audio = World ? World->GetAudioDevice() : GEngine->GetMainAudioDevice();
        if (Audio)
        {
            Audio->SetTransientPrimaryVolume(MasterVolume);
        }
    }
    // Motion blur through the engine's override, so every camera and post-process volume follows it. Client-local.
    if (IConsoleVariable* Blur = IConsoleManager::Get().FindConsoleVariable(TEXT("r.MotionBlur.Amount")))
    {
        Blur->Set(MotionBlurAmount(), ECVF_SetByGameSetting);
    }
    // The interface language, unless this run names one with -culture= (captures and tests pin their own).
    bool bLanguageChanged = false;
    FString CommandLineCulture;
    if (!FParse::Value(FCommandLine::Get(), TEXT("culture="), CommandLineCulture))
    {
        // No preference (a reset, or an undo back to none) returns to the system's language.
        FInternationalization& I18N = FInternationalization::Get();
        const FString Wanted = Language.IsEmpty() ? I18N.GetDefaultLanguage()->GetName() : Language;
        const FCulturePtr Target = I18N.GetCulture(Wanted);
        if (Target.IsValid() && I18N.GetCurrentLanguage()->GetName() != Target->GetName())
        {
            bLanguageChanged = I18N.SetCurrentLanguageAndLocale(Target->GetName());
        }
    }
    MarburgumUI::FPresentationOptions Options;
    Options.bHighContrast = bHighContrast;
    Options.bReducedMotion = bReducedMotion;
    Options.TextScale = TextScale();
    Options.NotificationTimeScale = NotificationTimeScale();
    const bool bThemeChanged = MarburgumUI::SetPresentationOptions(Options);
    return bThemeChanged || bLanguageChanged;
}
