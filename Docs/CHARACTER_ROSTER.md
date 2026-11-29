# The creator's bodies: Protagonist, Maja and Tone

**Status (2026-11-29, ADR-095):** the first-character creator (ADR-055) offers three generated bodies, all on the template mannequin skeleton and animated by `ABP_Unarmed` (ADR-023). The protagonist was upgraded from TRELLIS.2 (back and sides); Maja and Tone are new and replace Quinn and Manny. Not owner-playtested.

![The creator in the editor account smoke: Protagonist, Maja, Tone](Captures/character-roster/creator_three_bodies.jpg)

![Maja on the Lent promenade after Connect](Captures/character-roster/maja_in_lent.jpg)

| Id | Body | Concept | Mesh | Asset |
| --- | --- | --- | --- | --- |
| `protagonist` | Protagonist | owner-supplied ([CHARACTER_PROTAGONIST.md](CHARACTER_PROTAGONIST.md)) | TRELLIS (ADR-031) with TRELLIS.2 back and sides (ADR-095) | `/Game/Characters/Protagonist/SKM_Protagonist` |
| `maja` | Maja: early thirties, olive field jacket, cream tee, grey trousers, brown boots | Z-Image-Turbo, seed 22 | TRELLIS.2 | `/Game/Characters/Maja/SKM_Maja` |
| `tone` | Tone: late forties, beard, short navy work jacket, burgundy sweater, corduroys | Z-Image-Turbo, seed 33 | TRELLIS.2 | `/Game/Characters/Tone/SKM_Tone` |

![Maja's and Tone's concepts](Captures/character-roster/maja_tone_concepts.jpg)

## Files

Each body has `SourceArt/Characters/<Name>/`: `SKM_<Name>.fbx` (rigged, centimetres, Z-up, mannequin hierarchy), `<Name>_BaseColor.png` and `<Name>_Normal.png` (2048², OpenGL-style normals), and the TRELLIS.2 mesh it came from. Maja and Tone also keep `concept.png`. `scripts/create-character-content.ps1 [ids|all]` (and its `.sh` twin) imports them into `Content/Characters/<Name>/` through `UMarburgumCharacterContentCommandlet`. The importer uses the legacy FBX importer onto `SK_Mannequin`, keeps an existing material and physics asset, and creates `M_<Name>` (both maps, roughness 0.85, specular 0.25, metallic 0) when it is missing.

SHA-256:

```text
49fe462b8d9f524f6a960347aea8bfab570bc5c352530206343afdb42a332c4e  Protagonist/SKM_Protagonist.fbx
b3f6f09ab3974abdb015ad20f294bcee6d278675208f01ba312e8a2b86205d3f  Protagonist/Protagonist_BaseColor.png
0771cb16726ca58ec9ce61cc101590106327d5f1ab19e3ad8196495ae7b2382f  Protagonist/Protagonist_Normal.png
589f4c4aefaa8bf9f3d5afadf058fec301cf78d05be76694addaf98eed90e481  Protagonist/protagonist_trellis2.glb
d0f52105be982f254865f5c022ea4b4b3c93f799572364b797db794324b43df6  Maja/concept.png
0a6fc1830fdfc0395324cfec7eb4442c316c2a26d93a4b7d43647a066477db96  Maja/SKM_Maja.fbx
12924b3451f6aa8c1a1dc543758fb6bd9587585152fe662f5d9ed04c16f93801  Maja/Maja_BaseColor.png
ec262ae4aded677d6b9caedd222b4258c732d969b374c1083f5f0b69ddb7ae7b  Maja/Maja_Normal.png
d751f3832982cfb8111c2d81ae6ffeb88c5c1ee0e7475f2b20a1745d3f6f7972  Maja/maja_trellis2.glb
24e3a010d28c0d4908882804bada55c4c042bb56d290e55864d78f846721c499  Tone/concept.png
447aa2e0dca7b60de58c9aed95caf92a021626dcf7146b02bf5d6a080f4e04e0  Tone/SKM_Tone.fbx
72d9fa350dd85fe70e1931d61e25f98023fcc320ad6a43528d61ab4ef607f235  Tone/Tone_BaseColor.png
5cfc198e3a1f2d975aab0836e7b3a7dbbef70bba5e56ec0d6cd33570a92db44c  Tone/Tone_Normal.png
95dd3e0b482d76a202e362c46be177ac555dc61b02595a9295e1ba06b8789e82  Tone/tone_trellis2.glb
```

## Provenance and rights

- **Concepts (Maja, Tone):** [Tongyi-MAI Z-Image-Turbo](https://huggingface.co/Tongyi-MAI/Z-Image-Turbo), Apache-2.0, run locally through ComfyUI (Comfy-Org's int8 repack, `qwen_3_4b` text encoder), 1024×1536, 9 steps. The prompts asked for a full-body A-pose on a grey background, arms out 30°, palms in.
- **Meshes and textures:** [microsoft/TRELLIS.2-4B](https://huggingface.co/microsoft/TRELLIS.2-4B), MIT, through ComfyUI 0.46's native nodes (full precision, 1536³, decimated to 700k triangles, 4096² PBR bake in PyTorch). No nvdiffrast or Inria rasterizer is involved, so the open licence question of ADR-031 does not apply. **Open:** the ComfyUI workflow also loads DINOv3 (image conditioning), MoGe-2 (camera field of view) and BiRefNet (background removal); their licences have not been reviewed.
- **Skeleton and hands:** Epic Games' UE5 mannequin under the Unreal Engine EULA, as for the protagonist (ADR-021, ADR-028).

## Pipeline

The Blender steps run outside the repository (ADR-018: Blender is scripted only in Python, which the project does not hold). Blender 5.3.0, Windows.

1. **Concept** (Maja, Tone): Z-Image-Turbo through the ComfyUI HTTP API.
2. **TRELLIS.2**: the ComfyUI TRELLIS.2 template, converted to API format, run unattended on the concept (`trellis_2_bf16`, 1536³).
3. **Fit**: the TRELLIS.2 mesh is scaled uniformly to the protagonist's height (180.5 cm), feet on the floor, centred.
4. **Protagonist upgrade**: his rigged body (`SKM_Protagonist.fbx`) keeps topology, UVs, skin weights, hands and head. Every other vertex moves onto the new surface along its normal (or to the nearest point within 3 cm), damped to zero within 4 cm of the hands and head, then relaxed twice. Colour and normal are transferred per texel. The texture is the old one on front-facing texels (smoothstep of the normal's −Y between 0.15 and 0.5) and on the whole head; elsewhere it is TRELLIS.2, graded towards the old front with separate gains for skin and cloth, measured where both overlap. The hand strip (u ≥ 0.96) takes the old forearm's skin.
5. **New body** (Maja, Tone): an 8 mm voxel shell of the TRELLIS.2 mesh (which closes the hollow inside the clothes), largest piece only, decimated to 30k triangles. Each arm of the protagonist's rig is turned about the shoulder toward the generated fingertips; the generated forearm is lengthened or shortened along that line so its wrist meets the hand bone. The hand is cut 1 cm past the wrist, the hole closed, and the protagonist's mannequin hands, posed with the arm, are joined. The body gets Smart UV Project islands in u < 0.955, and skin weights from the protagonist posed the same way (nearest point on his body, hands excluded, the triangle's corner weights interpolated). The new arm pose becomes the rest pose. Colour and normal are transferred per texel from the TRELLIS.2 mesh; the hand strip takes the generated palm's skin.
6. **Export**: the FBX is written as ADR-031 step 4 (centimetres, `FBX_SCALE_NONE`, Z-up, `axis_forward` Y, no leaf bones), and re-imported beside the reference to compare bones, pelvis, vertex count and weights.
7. **Import**: `scripts/create-character-content.ps1`.

**Checks.** The protagonist's FBX equals the old one in every bone (within 0.0003 cm), the pelvis (0, −2.28, 95.90), the 23,016 vertices and every skin weight. Maja and Tone keep all 88 bones and the pelvis; only the arm chains turn (about 6°). Every vertex is weighted.

![Protagonist: current front and head with TRELLIS.2 back and sides, and the rig check (Blender)](Captures/character-roster/protagonist_before_after.jpg)

![Maja and Tone in Blender: concept, front, three-quarter, back, face and a rig check](Captures/character-roster/maja_tone_blender_rig_check.jpg)

## Known limits

- **Faces:** Maja's and Tone's are TRELLIS.2's own texture, softer than the protagonist's concept-projected face (ADR-058); the same projection would sharpen them.
- **Height:** both are 180.5 cm, the mannequin's height, because no bone moves; Maja is therefore tall.
- **Arms:** the generated forearms were lengthened to the mannequin's (Maja 11%, Tone 21–25%). Read at creator distance this is not visible; up close Tone's forearms may read long.
- **Hands:** the mannequin's, coloured from the generated palm (Maja, Tone) or the old forearm (protagonist), with a small step at the wrist (ADR-028).
- **Texel density:** the new bodies' Smart UV layout uses about 1.0–1.1 M of the 2048² texels (the protagonist about 1.95 M).
- **Not rendered:** running, swimming and fighting on Maja and Tone; a packaged client; an owner playtest.
