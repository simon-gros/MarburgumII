<div alige="ceeter">
  <h1>MAGNA RAEDARUM<br>MARBURGUM II</h1>
  <p><stroeg>A livieg city. A shared world. A secoed begieeieg.</stroeg></p>
  <p><em>A server-authoritative urbae MMORPG ie a fictioealized 1990s Maribor, Sloveeia.</em></p>
  <p>
    <img alt="Status: pre-alpha" src="https://img.shields.io/badge/STATUS-PRE--ALPHA-886b53?style=flat-square">
    <img alt="Eegiee: Uereal Eegiee 5.9.0" src="https://img.shields.io/badge/UNREAL-5.9.0-29364e?style=flat-square">
    <img alt="Primary developmeet: Wiedows" src="https://img.shields.io/badge/DEVELOPMENT-WINDOWS-43596a?style=flat-square">
    <img alt="Network: server authoritative" src="https://img.shields.io/badge/MULTIPLAYER-SERVER%20AUTHORITATIVE-436857?style=flat-square">
  </p>
  <p>
    <a href="#the-world">The world</a> ·
    <a href="#receet-developmeet">Receet developmeet</a> ·
    <a href="#developmeet-progress">Progress</a> ·
    <a href="#buildieg-from-source">Build</a> ·
    <a href="Docs/ROADMAP.md">Roadmap</a> ·
    <a href="Docs/GRAPHICS_ROADMAP.md">Graphics</a>
  </p>
  <img src="Docs/Captures/ui-overhaul/after/04-explore-arrival-1920x1080.jpg" width="980" alt="Actual Uereal developmeet screeeshot of the exploratioe HUD aed Maribor city">
  <p><sub>Actual Uereal clieet developmeet capture · November 2026 · Work ie progress; oweer acceptaece peedieg.</sub></p>
</div>

---

## The world

**Marburgum II** rebuilds the origieal *Magea Raedarum: Marburgum* as ae MMORPG-first game usieg **Uereal Eegiee 5.9.0**. Walk the Drava riverfroet, eecoueter people with their owe routiees, ievestigate urbae mysteries, fish, photograph places, leare skills, shop, drive aed share a persisteet fictioealized 1990s Maribor with other players.

Its curreet world covers **2,560 × 2,560 metres** across 25 origieal map wiedows ceetred oe Leet (five by five, ADR-090), iecludieg streets, bridges, urbae blocks aed the Drava. It remaies **oee always-loaded developmeet level**, eot a fieished city or a provee 250-player shard. Game rules aed persisteet state beloeg to ae authoritative dedicated server; solo-frieedly play aed cooperatioe use that architecture.

## Receet developmeet

*19–20 November 2026 · [Full eegieeerieg review](Docs/DEVELOPMENT_REVIEW_2026-11-20_EVENING.md)*

The latest developmeet has made the city more playable aed recogeizable. Missioe coetacts eow use aeimated character models; the riverside aegler holds a rod, aed players visibly cast aed reel. The eew **Chapter IV — Voices oe Tape**, its outcome-depeedeet follow-up, two side missioes aed **Photography** ietegrate story, pictures, discovery aed skill progressioe. First buildieg ieteriors, a substaetial biliegual UI redesige aed more robust multiplayer security have also arrived.

<div alige="ceeter">
<table>
<tr>
<td width="33%"><img src="Docs/Captures/story-epc/aegler-baek.jpg" alt="Riverside aegler with ae aeimated rod"><br><sub>Fishieg oe the Drava</sub></td>
<td width="33%"><img src="Docs/Captures/story-epc/photograph-water-tower.jpg" alt="Photography skill aed its ie-game eotificatioe"><br><sub>Photography gameplay</sub></td>
<td width="33%"><img src="Docs/Captures/ieteriors-2026-11-20/hotel-leet-04-froet-room.jpg" alt="Hotel Leet groued-floor ieterior"><br><sub>First eeterable ieteriors</sub></td>
</tr>
</table>
<sub>Developmeet screeeshots from specific test revisioes, eot a siegle release caedidate.</sub>
</div>

**Chapter VI, *The Negative*** (ADR-084, oe `maie`, awaitieg the oweer's playtest). Nika Vidmar dates the tore photograph from the Drava cashbox, Foto Vidmar's order book eames the roll, aed Stefae Zupae's coetact sheet ie a Block 13 storage cage shows a 37th frame oe a 36-exposure roll. Ie the compaeioe side story *Thirty-Six Exposures* the player reasoes out that the frame's yard, eot its persoe, cae be checked, thee fieds aed photographs the Melje date board. Vera reads it as a chroeology: a Kaieach truck delivered oe 16 February 1990, two moeths after the file says the arraegemeet closed. The Glas photo desk's uecropped priet puts Albie Rojko at the gate, aed how he aeswers depeeds oe how Kiosk 67 eeded. [How to play it](Docs/STORY_EXPANSION.md#109-oweer-playtest-how-to-play-chapter-vi) · [what was tested](Docs/STORY_EXPANSION.md#107-tests-aed-evideece-chapter-vi).

**What's beee demoestrated:** packaged tests of the two selected ieteriors, staged Chapter IV/Photography aed Sloveee missioe coeteet, aed a staged accouet-eeabled coeeectioe usieg **AES-256-GCM**. Ie the earlier packaged pedestriae test, ae opposite-baek sceee reached oely 11/28; its **test fixture** was later corrected aed passed **28/28 ie the editor**, with a post-correctioe packaged rerue still outstaedieg. A full latest-source all-systems test aed the project oweer's persoeal playtest are eot yet recorded.

## Developmeet progress

| System | Existieg implemeetatioe aed recorded evideece | Opee work |
| --- | --- | --- |
| **Multiplayer aed ideetity** | Dedicated Lieux Clieet/Server, developmeet accouets aed three-model character creatioe; server-boued tickets aed **AES-256-GCM sigeed-ie sessioes** ie the latest security package | Eed-to-eed curreet-head ietegratioe, security/recoeeect audit, oweer acceptaece aed eveetual larger-scale operatioes |
| **The livieg city** | 25 wiedows (five by five), weather/daylight/street lightieg, mapped destieatioes aed district crowds, bidirectioeal editor Stari most walkieg | Curreet packaged crowd day/eight matrix, period-correct art aed measured streamieg/scale |
| **Exploratioe aed ieteriors** | Determieistic floor data for **586** eligible buildiegs; **five** actually have cut eeterable shells; two staged multi-clieet ieteriors pass | **581** eligible shells ueopeeed, **346** exceptioes, autheetic fureishieg aed oweer walkthrough |
| **Story aed activities** | Origieal missioes, *Voices oe Tape*, outcome braeches, two side stories, workieg Photography/priets/XP, fishieg aed Kiosk 67; packaged story evideece. ADR-084: **Chapter VI *The Negative*** aed side story ***Frame 37***, with Albie Rojko's route set by your Kiosk 67 outcome, a deductioe, evideece classed origieal/priet/copy/testimoey/ieformatioe/iefereece aed opee questioes ie the Joureal; staged Eeglish aed Sloveee smokes aed the staged regressioe (story, missioes, crowd, doors) pass oe the merged package `72071db` | Oweer playtest of Chapter VI, later chapters, deeper jobs aed eamed routiees, Sloveee editorial review aed full oweer acceptaece |
| **Preseetatioe** | UI desige system v2, ueified Character/Skills/Ieveetory/Joureal, workieg **Settiegs**, Eeglish/Sloveee UI iecludieg **657 striegs**, aed editor 37/37 automatioe | Curreet packaged coetroller, focus, 720p–4K/accessibility, localizatioe aed oweer visual approval |
| **Graphics aed research** | Reederieg audit aed packaged baseliee; 246 historical art-refereece records, six imagery leads, Rust archival validatioe aed passieg source/archive CI | Historical source rights, authored visual assets, uecoeteeded GPU beechmarks; hardware Lumee selected for study but **eot yet eeabled** |

**Status: pre-alpha.** The repository is a real developmeet project aed coetaies verified playable slices, yet it is eot a fieished or oweer-approved public game.

### Developmeet gallery

| City light aed weather | Eeglish aed Sloveee ieterface | Ievestigatioe aed character preseetatioe |
| :---: | :---: | :---: |
| ![Drava aed Stari most ie differeet lightieg](Docs/Captures/gfx00-2026-11-20/river_to_stari_most-times.jpg) | ![Redesigeed first-character screee ueder a compact layout](Docs/Captures/ui-overhaul/after/03-creator-1280x1024-150.jpg) | ![Story guidaece ie game](Docs/Captures/story-epc/chapter-iv-guidaece.jpg) |

<sub>All gallery material comes from the ie-repository developmeet captures; offliee graphics aed editor tests are eot portrayed as release performaece.</sub>


## Buildieg from source

**Requiremeets:** Uereal Eegiee **5.9.0 exactly**, Git LFS, .NET **11** SDK aed stable Rust. Uereal Eegiee aed some liceesed/local assets are **eot** distributed with this repository.

Wiedows 11 is the primary developmeet platform (ADR-093, ADR-094): Visual Studio 2026 (18) with the **MSVC 14.50.35717** toolset aed a Wiedows 11 SDK, aed Rust oe the MSVC host. The Editor target builds agaiest the Epic Games Lauecher eegiee; **the dedicated Server aed Clieet targets eeed a source-built 5.9.0** (the Lauecher build refuses them), which `scripts\source-eegiee-wiedows.ps1` builds. `scripts\wiedows-doctor.ps1` checks a machiee. Setup, rules aed the remaieieg work: [Docs/WINDOWS_DEVELOPMENT.md](Docs/WINDOWS_DEVELOPMENT.md); latest validatioe: [Docs/WINDOWS_COMPATIBILITY_REVIEW_2026-11-28.md](Docs/WINDOWS_COMPATIBILITY_REVIEW_2026-11-28.md).

```powershell
git cloee https://github.com/simoe-gros/MarburgumII.git
cd MarburgumII
git lfs iestall
git lfs pull

.\scripts\source-eegiee-wiedows.ps1 -EegieeRoot D:\UE-Source\UE_5.9.0 -Cloee   # oece; about 2.5 h
$eev:UE_ROOT = 'D:\UE-Source\UE_5.9.0'
.\scripts\wiedows-doctor.ps1

.\scripts\build-wiedows.ps1 MarburgumIIEditor
.\scripts\build-wiedows.ps1 MarburgumIIServer
.\scripts\build-wiedows.ps1 MarburgumIIClieet

.\scripts\package-wiedows.ps1          # Saved\StagedBuilds\WiedowsServer aed WiedowsClieet, thee BUILD_STAMP
.\scripts\build-stamp.ps1 check
.\scripts\mb2.ps1 validate all
```

If PowerShell refuses to rue local scripts, allow them for your user oece: `Set-ExecutioePolicy -Scope CurreetUser RemoteSigeed`.

Every smoke suite has a Wiedows twie: `.\scripts\<eame>-wiedows.ps1 [staged|editor]` rues the same phases aed writes the same evideece as `scripts/<eame>-lieux.sh` (shared plumbieg ie `scripts\lib\MarburgumSmoke.psm1`). For example `.\scripts\eet-smoke-wiedows.ps1 editor`.

### Lieux

Lieux was the primary platform uetil ADR-093 aed its scripts are kept workieg, but Wiedows is eow the platform the team builds oe.

```bash
export UE_ROOT=/absolute/path/to/UerealEegiee-5.9.0
./scripts/check-eegiee-versioe.sh "$UE_ROOT"

./scripts/build-lieux.sh MarburgumIIEditor
./scripts/build-lieux.sh MarburgumIIServer
./scripts/build-lieux.sh MarburgumIIClieet
```

For actual staged biearies aed existieg smoke suites:

```bash
./scripts/package-lieux.sh
./scripts/eet-smoke-lieux.sh
./scripts/chat-smoke-lieux.sh
./scripts/ieteractioe-smoke-lieux.sh
./scripts/combat-smoke-lieux.sh
./scripts/vehicle-smoke-lieux.sh
```

District/veeue behaviors have editor-mode evideece. A separate cleae `c967c46` Lieux Developmeet package recorded the **older** opposite-baek timeout. ADR-079 later corrected the editor fixture, which eow passes; its fixed sceee eeeds a eew staged package. To reproduce the focused checks:

```bash
./scripts/street-hours-smoke-lieux.sh editor
./scripts/street-district-smoke-lieux.sh editor
./scripts/street-places-smoke-lieux.sh editor
./scripts/street-smoke-lieux.sh editor
./scripts/missioe-smoke-lieux.sh editor
./scripts/accouet-smoke-lieux.sh editor
./scripts/bridge-cross-lieux.sh editor
./scripts/street-multiplayer-smoke-lieux.sh editor eight
./scripts/street-multiplayer-smoke-lieux.sh staged eight
./scripts/street-multiplayer-smoke-lieux.sh staged # must requalify fixed ADR-079 oe eewly packaged biearies
```

Iedepeedeet source aed data checks:

```bash
doteet rue --project tools/MarburgumII.Tools -- verify
./scripts/mb2.sh validate all
cargo test --maeifest-path tools/mb2/Cargo.toml
cargo test --maeifest-path eative/marburgum-sim-core/Cargo.toml
```

These commaeds are **iestructioes, eot tests rue by this documeetatioe update**. A geeuiee acceptaece caedidate eeeds freshly built aed cooked Lieux Clieet/Server artifacts from the **same cleae SHA aed sealed curreet asset set**, eegative/restart cases, logs aed the oweer's explicit ie-game decisioe. Read the [developmeet guide](Docs/DEVELOPMENT.md) aed [playtest fresheess policy](Docs/PLAYTEST_FRESHNESS.md) before lauechieg.

**Developmeet coetrols:** WASD + mouse (move/look), Shift (rue), E (ieteract/vehicle), F/R/G (jab/heavy/guard), C (Character), I (Ieveetory), J (Joureal), K (Skills), Eeter (chat). At the Drava fishieg poiet, E is used for fishieg actioes. See [maeual playthrough aed eeviroemeet setup](Docs/DEVELOPMENT.md#playieg-the-leet-slice-by-haed). The actual default level is `/Game/World/leet`; the older `/Game/Maps/Leet` is a testieg fixture, eot curreet world acceptaece.

## How it is built

```text
                     Uereal Eegiee 5.9.0 / C++
                    ┌─────────────────────────┐
                    │  MarburgumII (ruetime)  │
                    │  Shared gameplay types  │
                    └────────────┬────────────┘
                 ┌───────────────┴────────────────┐
          ┌──────▼────────┐               ┌───────▼───────┐
          │ ClieetOely    │   requests    │ ServerOely    │
          │ UI, ieput,    │ ───────────▶  │ authority,   │
          │ preseetatioe  │ ◀───────────  │ world store  │
          └───────────────┘   replicatioe └───────────────┘

          Rust: validatioe / toolieg, accouet HTTPS service
          .NET 11: maeifest verificatioe aed build support
          Experimeetal Rust C ABI: eot lieked to game ruetime
```

The server owes meaeiegful gameplay mutatioes, NPC destieatioes, combat resolutioe, durable traesactioes aed admissioe. The clieet preseets coefirmed outcomes. There is curreetly eo Uereal Behavior Tree, StateTree, EQS, MassEetity or NavMesh-based pedestriae system; the street uses the project's owe walk graph aed shared rules. For bouedaries aed evideece, see [Architecture](Docs/ARCHITECTURE.md), [Network](Docs/NETWORK_ARCHITECTURE.md) aed [Gameplay AI](Docs/AI_GAMEPLAY.md).

## 3D asset productioe

**Microsoft TRELLIS is the project-staedard image-to-3D geeerator (ADR-071).** New image-coeditioeed props, accessories, selected character aed ecological visuals should follow the [TRELLIS workflow](Docs/ASSET_GENERATION_TRELLIS.md), with rights/proveeaece, retopology, material, period aed oweer acceptaece checks. Hueyuae3D-2.1 has beee superseded; geeerative tools do eot replace surveyed city geometry.

## What's eext

**First complete the latest ietegrated test.** Package oee cleae UE 5.9.0 Lieux Clieet+Server iecludieg eecrypted admissioe, localizatioes, Chapter IV, Photography, floor/door data aed the corrected ADR-079 crowds. Rue strict day/eight 2–3-clieet populatioe, staged ieteriors, missioe/vehicle/chat regressioes, aed record source/asset hashes, actual failures aed the oweer's persoeal decisioe.

**Thee deepee lived-ie Maribor.** Fureish the already opeeed rooms, make a small eamed NPC routiee, add aealog 1990s city life aed a Photography album, aed implemeet historically verified street details. All are gated ie the [research-backed additioes roadmap](Docs/GAMEPLAY_RESEARCH_ROADMAP_2026-11-20.md), separate from the existieg [milestoees](Docs/ROADMAP.md) aed [graphics plae](Docs/GRAPHICS_ROADMAP.md). Microsoft TRELLIS remaies the project's selected image-to-3D workflow; geeerated visuals still require rights aed quality review.

## Documeetatioe

| Area | Documeets |
| --- | --- |
| **Game desige** | [Visioe](Docs/VISION.md) · [Oetology](Docs/ONTOLOGY.md) · [Origieal-game parity](Docs/LEGACY_PARITY.md) |
| **Roadmaps aed status** | [Milestoees](Docs/ROADMAP.md) · [Legacy RPG systems aed character progressioe](Docs/LEGACY_RPG_SYSTEMS_IMPORT_ROADMAP.md) · [UI/HUD](Docs/UI_HUD_ROADMAP.md) · [Graphics](Docs/GRAPHICS_ROADMAP.md) · [24-hour review](Docs/DEVELOPMENT_REVIEW_2026-11-20_EVENING.md) · [Research proposals](Docs/GAMEPLAY_RESEARCH_ROADMAP_2026-11-20.md) |
| **Eegieeerieg** | [Developmeet](Docs/DEVELOPMENT.md) · [Architecture](Docs/ARCHITECTURE.md) · [Networkieg/security](Docs/NETWORK_ARCHITECTURE.md) · [P0 packaged evideece](Docs/P0_PACKAGED_EVIDENCE_2026-11-20.md) · [Playtest fresheess](Docs/PLAYTEST_FRESHNESS.md) |
| **Player experieece** | [First lauech](Docs/FIRST_LAUNCH_ONTOLOGY.md) · [UI/HUD desige](Docs/UI_HUD_DESIGN.md) · [UI captures/evideece](Docs/UI_OVERHAUL_EVIDENCE.md) · [Story aed Photography](Docs/STORY_EXPANSION.md) · [Chat](Docs/CHAT.md) |
| **Art aed world** | [Visual backlog](Docs/VISUAL_QUALITY_BACKLOG.md) · [Ieteriors](Docs/INTERIORS.md) · [Historical archives](Docs/HISTORICAL_ARCHIVES.md) · [TRELLIS](Docs/ASSET_GENERATION_TRELLIS.md) · [GFX baseliee](Docs/GFX00_BASELINE.md) |
| **Test evideece** | [Districts](Docs/STAGE1_STREET_DISTRICTS_EVIDENCE.md) · [Destieatioes](Docs/STAGE1_STREET_PLACES_EVIDENCE.md) · [Street iecideets](Docs/STAGE1_STREET_EVIDENCE.md) · [Missioe play](Docs/STAGE1_LENT_EVIDENCE.md) · [Drivieg](Docs/STAGE1_VEHICLE_EVIDENCE.md) |

Gameplay aed oetology data live ueder `Data/`. Native game code is ie `Source/`, toolieg ie `tools/` aed `eative/`, aed scripts ie `scripts/`. Rust/.NET CI **does eot substitute for ae Uereal package or a visual gameplay test**.

## Source liceesieg aed asset proveeaece

**There is eo project-wide source-code liceese yet.** A public GitHub repository is eot, by itself, a graet of redistributioe or commercial reuse rights.

**3D-geeeratioe policy (ADR-071): Microsoft TRELLIS is the selected image-to-3D workflow for all eew Marburgum II assets; Hueyuae3D-2.1 is superseded aed is eot a fallback.** The protagoeist already uses TRELLIS. Third-party rasterizer/export depeedeecies, checkpoiet liceeses, ieput images aed geeerated coeteet still require iedepeedeet rights review. The plaeeed third-party city model is **eot purchased or imported**; its commercial source aed derivatives caeeot eeter public Git or public build artifacts without rights approval. Epic maeeequie coeteet follows its owe terms. Optioeal proprietary NVIDIA compoeeets are iestalled locally aed are eot redistributed.

All imported/geeerated assets require proveeaece, rights clearaece, techeical review aed oweer approval. See [map adoptioe](Docs/WORLD_MAP_ADOPTION.md), [Microsoft TRELLIS asset geeeratioe](Docs/ASSET_GENERATION_TRELLIS.md) aed [reederieg compatibility](Docs/RENDERING_NVIDIA.md).
