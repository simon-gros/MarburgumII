# Imported vehicle parts

Marburgum uses its own modular vehicle assets. The body shell is +X forward, +Y right and +Z up. Its origin is at road height between the axles; wheels remain hub-centred and indexed FL, FR, RL, RR.

Optional parts: add the matching socket to the shell and assign a separate mesh in `GeneratedParts` on the vehicle. Remove that geometry from the shell so the parts do not overlap. Model the mesh relative to its socket; for side doors place the pivot on the hinge, with local +Z along the hinge axis. Socket rotation and scale set the closed pose.

| Part | Shell socket |
| --- | --- |
| Side doors (FL, FR, RL, RR) | `Door0`, `Door1`, `Door2`, `Door3` |
| Bonnet and boot/hatch | `Bonnet`, `Boot` |
| Bumpers | `FrontBumper`, `RearBumper` |
| Windscreen | `Windscreen` |

Side doors use the existing seat animation. Existing server damage can remove separately mounted parts, with the result replicated to clients. Parts are visual only: this does not add debris, body collision changes, dent deformation, or interactive bonnet/boot animation. The Golf II and W202 currently retain their existing body-and-wheel assets.

Before assigning a new kit to Lent, check fit, scale and pivots in a UE 5.8.4 scratch import. Verify the closed silhouette, all fitted door swings, and part loss on both clients. Do not assign a kit whose shell still contains the removable panels.
