# Updated OpenMW performance build

This fork combines OpenMW development revision `0ca40dbaf5b530d15265b126d446240ea6c7851f` (0.53.0 development) with kartoffels-ci/openmw `wip-merged` revision `fefb35e4a51c98da305c2b6031af34666973d84f`.

Preserved features include Intel Masked Occlusion Culling, terrain and simplified static occluders, active-grid object paging culling, the occlusion debug overlay, shadow temporal reuse with its staleness limit and frustum expansion, soft shadows, and in-game shadow controls. The bundled MOC code retains its x86 SIMD dispatch and ARM sse2neon support. Original branches and commit history are retained.

## Enable the performance features

The original defaults are preserved: occlusion culling is off and shadow update interval is 1. Merge the settings from `performance-preset.cfg` into your OpenMW `settings.cfg`, under the matching section names, then restart OpenMW. On Windows the usual location is `Documents\My Games\OpenMW\settings.cfg`. Keep your other settings.

The supplied preset enables software occlusion culling and sets shadow update interval to 2. Shadow reuse matters when shadows are enabled. These are experimental optimizations: measure frame times in your own dense scenes. Occluded shadow casters can lose shadows; temporal reuse can produce shadow lag or brief artifacts. Set `occlusion culling = false` or `shadow update interval = 1` to disable the corresponding feature.

## Actor processing levels

Like Oblivion, the physics can process actors by levels instead of all of them in full every step. With
`actor processing levels = true` under `[Physics]` (in the preset; off by default):

- An actor standing still on the ground, with no movement and nothing pushing it, is not simulated. It stays
  where it stands until it moves again.
- A moving actor on the ground more than 4,096 units (half a cell) from the player is simulated every other
  physics step, covering twice the distance each time. Half of such actors run in each step.

The player, falling or pushed actors, and actors near the player are always simulated in full. In OpenOB's test
of 111 NPCs in Oblivion's Anvil, frame time fell from 7.4 ms to 4.5 ms and physics from 2.2 ms (plus 4.4 ms in
its worker thread) to 0.16 ms (plus 0.26 ms), most of them standing. In Morrowind's Balmora with 100 extra
nix-hounds (130 actors), physics was already cheap (0.45 ms plus 0.75 ms) and frame time did not change
(6.5 ms either way); the gain depends on how many actors stand still. Distant actors may move in coarser steps;
set it to false to compare.

## Build on Windows

Install Visual Studio 2022 Build Tools with the C++ desktop workload, Git, and 7-Zip. In PowerShell at the repository root run:

```powershell
powershell -ExecutionPolicy Bypass -File CI\build-windows-release.ps1 -Jobs 4
```

The script installs the upstream dependency versions into `deps`, verifies the vcpkg archive against the official SHA-512 manifest, configures x64 `Release` with link-time optimization, builds all desktop programs and the three upstream test suites, runs those suites, stages the portable program, runs its version command, and writes a ZIP and SHA-256 checksum into `release`.

The Windows Performance Release workflow provides the same build through GitHub Actions. Game data is not included. A Release configuration is an optimized build of this development fork, not an official stable OpenMW release. Testing with real game data and target GPUs is required to assess visual correctness and performance.


## Adjustable soft shadows (performance release 2)

In the PC game open Options → Video → Shadows, enable Soft Shadows, then set
Soft Shadow Width. The 0.5–3.0 multiplier is independent of map resolution;
1.0 preserves the existing soft filter. It updates through the normal Shadows
settings handler. The eight-sample count and all culling/shadow-reuse features
are retained. Higher widths may reduce small contact shadows.

For settings.cfg, merge into the existing [Shadows] section:

    soft shadows = true
    soft shadow radius = 1.5

This setting belongs to the performance build; stock OpenMW 0.51 requires this
build or its own compatible shader modification. Existing defaults remain.
