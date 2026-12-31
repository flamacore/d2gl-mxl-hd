# D2GL HD-2D for Median XL

**A modern renderer for _Median XL Sigma_: dynamic lights and soft shadows, a real perspective camera, parallax depth, ground mist, tilt-shift depth of field and temporal anti-aliasing, on top of the D2GL OpenGL wrapper.**

<p align="center">
  <img src="docs/media/hero.webp" alt="The Rogue Encampment with dynamic lighting, ray tracing, shadows and the perspective camera" width="820">
</p>

<p align="center">
  <b><a href="https://github.com/flamacore/d2gl-mxl-hd/releases/latest">⬇ Download the latest release</a></b>
</p>

Median XL still runs on Diablo II 1.13c's engine: its pre-rendered sprites, its isometric layout, its game logic. This fork of
[D2GL](https://github.com/bayaraa/d2gl) catches what the game draws and gives it a second life in the spirit of HD-2D games: every
glowing spell, torch and aura becomes a real light, characters cast shadows, the world sits under a perspective camera instead of a
flat projection, and the old sprites get depth, relief and smoother edges. Everything is tunable live in game, and one switch turns it
all off for a quick before/after.

- 💡 **Dynamic lighting:** spells, fire, auras and glowing items light the scene around them, with up to 48 lights at once.
- 🌑 **Soft shadows:** characters, monsters, objects and walls cast shadows from nearby lights, traced in a fake 3D scene.
- 🎥 **Perspective camera:** near things larger, far things smaller, walls and trees lean, and the world parallaxes as you move. Tilt
  and zoom are adjustable, and mouse picking follows the camera.
- 🪨 **Surface relief and parallax depth (POM):** floor stones, wall masonry and characters catch the light, and floor bumps shift
  with the camera.
- 🌫️ **Ground mist:** a ray-marched, drifting cloud layer at the far edges that characters and spells stick out of.
- 📷 **Tilt-shift depth of field:** the area around your character stays sharp, the far and near edges blur.
- ✨ **Ambient occlusion, bounced light and wet floors:** contact shading under walls and props, light that picks up the colour of
  what it hits, and rain-soaked ground that reflects lights.
- 🧼 **Cleaner image:** an edge-aware sprite filter that removes grit without blurring, temporal anti-aliasing against shimmer, and
  animation smoothing between game ticks.
- 🟩 **NVIDIA DLSS (optional, off by default):** DLAA in place of TAA, and the unofficial DLSS 5 neural rendering on top. You bring
  NVIDIA's DLLs yourself; see [NVIDIA DLSS](#nvidia-dlss-optional).
- 💡 **Ray tracing (optional, on where supported):** shadows, ambient occlusion, one-bounce global illumination and floor reflections
  traced with DXR through the 3D depth's scene; see [Ray tracing](#ray-tracing-optional).
- 🎚️ **Live settings (Ctrl+O → HD-2D tab):** every effect has its own switch and sliders, plus a master switch (**Ctrl+Shift+O**).

### Before & after

<p align="center">
  <img src="docs/media/before-after.gif" width="820" alt="The same frame with the HD-2D effects off and on">
  <br><sub>Same frame, the HD-2D master switch (Ctrl+Shift+O) off and on.</sub>
</p>

---

## Effects one by one

Every effect can be switched on its own. Each pair below is the same moment with one effect off and on and everything else unchanged.
The shots are from the Rogue Encampment at 2560×1440 with the default settings; the subtler effects are shown as close-up crops.

| Effect | Off | On |
|---|:---:|:---:|
| **Dynamic lighting**<br><sub>Glowing effects light the scene. Darkness and spell brightness are separate sliders.</sub> | <img src="docs/media/lighting-off.webp" width="360"> | <img src="docs/media/lighting-on.webp" width="360"> |
| **Light shadows**<br><sub>Soft shadows from nearby lights, traced for the strongest lights in 3D mode.</sub> | <img src="docs/media/shadows-off.webp" width="360"> | <img src="docs/media/shadows-on.webp" width="360"> |
| **Perspective camera**<br><sub>Strength, tilt and zoom.</sub> | <img src="docs/media/persp-off.webp" width="360"> | <img src="docs/media/persp-on.webp" width="360"> |
| **Parallax depth (POM)**<br><sub>Floor bumps get depth that shifts with the camera.</sub> | <img src="docs/media/pom-off.webp" width="360"> | <img src="docs/media/pom-on.webp" width="360"> |
| **Surface relief**<br><sub>Floors, and walls and characters, on separate sliders.</sub> | <img src="docs/media/relief-off.webp" width="360"> | <img src="docs/media/relief-on.webp" width="360"> |
| **Ray tracing**<br><sub>Ray-traced AO, bounced light and floor reflections in place of the screen-space ones: light stays where it is cast.</sub> | <img src="docs/media/rt-off.webp" width="360"> | <img src="docs/media/rt-on.webp" width="360"> |
| **Bounced light**<br><sub>Lit surfaces light their surroundings in their own colour (screen-space, with ray tracing off).</sub> | <img src="docs/media/gi-off.webp" width="360"> | <img src="docs/media/gi-on.webp" width="360"> |
| **Sprite filter**<br><sub>Edge-aware smoothing: straight edges stay straight, grit is averaged away.</sub> | <img src="docs/media/filter-off.webp" width="360"> | <img src="docs/media/filter-on.webp" width="360"> |
| **Temporal anti-aliasing**<br><sub>Finer edges, no shimmer while scrolling.</sub> | <img src="docs/media/taa-off.webp" width="360"> | <img src="docs/media/taa-on.webp" width="360"> |

<p align="center">
  <img src="docs/media/settings-tab.webp" width="620" alt="The HD-2D settings tab">
  <br><sub>The HD-2D tab (Ctrl+O).</sub>
</p>

---

## Requirements

| | |
|---|---|
| **Game** | Median XL Sigma, installed through the official MXL launcher. |
| **Renderer** | Glide (the effects are Glide only; DDraw keeps plain D2GL). |
| **GPU** | OpenGL 4.1 or newer. The effects are much heavier than plain D2GL: a recent dedicated GPU is recommended. Developed on an RTX 4080 SUPER. |
| **OS** | Windows 10 or 11. Linux/macOS through Wine are untested with these effects. |

## Installation

1. **Enable D2GL in the launcher.** Open the MXL launcher, click the gear icon next to the big red button, read and acknowledge the
   notice next to **Unofficial Graphics Drivers**, tick **Glide3x.dll**, and close the launcher.
2. **Download** the zip from the [latest release](https://github.com/flamacore/d2gl-mxl-hd/releases/latest).
3. **Replace `glide3x.dll`.** In your Median XL folder (`C:\Games\median-xl` unless you chose another), rename the existing
   `glide3x.dll` to `glide3x.dll.original`, then copy the new `glide3x.dll` in.
4. **Play.** Start the game from the launcher as usual. Press **Ctrl+O** in game and open the **HD-2D** tab.

Your existing `d2gl.ini` settings are kept; new options start at their defaults and are saved there when you change them.

**Uninstall:** delete `glide3x.dll` and rename `glide3x.dll.original` back.

> **Note:** the MXL launcher may restore its own `glide3x.dll` when it updates the game. If the HD-2D tab is missing, copy the file
> in again.

> [!IMPORTANT]
> **AI Disclosure:** No generative AI model was used in any process. I actually have rejected a few pull requests that have added AI upscaling. Shaders & tech art work is my own (which is the whole thing here). I have 15+ years of experience in the industry and counting. It's a little bit disheartening to see my own work labelled AI. I of course use Claude to help me code & especially handle boilerplate code like deep engine hooks or just copying my shaders that have existed long before AI has to the project. I also use it for Matrix math for the camera for example but what it needs definitely comes from me. Nothing is designed by AI. Everything is solely my design, my intention and my art direction. Like it or not, that's another discussion but know that every bit there is intention. Not AI dark magic.

## Settings

Everything is on the **HD-2D** tab of the in-game menu (**Ctrl+O**). The **HD-2D Effects** checkbox at the top is a master switch:
it parks every effect without losing your settings, for a quick comparison. **Ctrl+Shift+O** flips it in game without opening the menu.

| Section | What you can change |
|---|---|
| Perspective Camera | on/off, strength (camera distance), tilt, zoom, fill corners; Camera Life (trailing camera, fight zoom) |
| Parallax Depth | on/off, bump depth |
| Depth of Field | on/off, blur, focus range |
| Sprite Filter | on/off, strength, edge threshold, steering kernel or xBR |
| Effects Resolution | top of the tab: the resolution the costly effects (traced shadows, ray tracing) are worked out at, 25-100% of the render size |
| Temporal Anti-Aliasing | on/off, weight of each new frame |
| NVIDIA DLSS | Off or DLAA; DLSS 5 (unofficial): detail and colour strength, highlight guard, style, model preset, intensity, local structure, local tone, model resolution |
| Ray Tracing | on/off, scene detail, accumulation; shadows (rays); ambient occlusion (strength, radius, rays); global illumination (strength, reach, rays); reflections (strength, length, roughness) |
| Animation Smoothing | on/off |
| Dynamic Lighting | intensity, reach, darkness, flicker calming, spell brightness |
| Surface Relief | floors; walls and characters |
| Light Shadows | strength, softness, length, reach, number of shadowed lights, sprite thickness, contact shadows, hide D2's own shadows |
| Ambient Occlusion | strength, blur, contact darkness and length, cavity darkness and radius |
| Bounced Light | strength, reach |
| Wet Floors | darkening, reflection strength and length (while it rains) |
| Ground Mist | thickness, layer height, start distance |
| Light Bloom | strength, radius, halos of lights in the mist |
| Sun & Moon | outdoors only: strength, direction, elevation, cloud shadows |
| Distance Haze | strength, start |
| Rim Light | strength, width (characters) |
| Depth Occlusion | strength, radius |
| Reflections | strength, gloss of dry floors (wet floors mirror) |
| Specular Highlights | strength, shininess |
| Act Colors | how strongly each act tints the mist and haze, thicker cave mist |
| Rounded Characters | strength, reach from the outline |
| Light Shafts | strength, sun shafts |
| Floating Particles | density, brightness, fireflies |
| Player Light | strength, radius (casts shadows) |
| Water | strength, ripple size, ripple speed |
| 3D Depth | 3D point lights, depth darkening, a debug view of the depth |

Some effects lean on others: **Parallax Depth** needs the perspective camera and dynamic lighting, **Depth of Field** needs TAA, and
**3D Depth** makes Light Shadows trace every shadowed light. Sun & Moon, Depth Occlusion, Reflections and Specular Highlights need
3D Depth. With TAA on, traced shadows are smoothed over frames, so thin and fading shadows don't look dithered.

**Performance tips:** lower **Effects Resolution** first: ray tracing, traced shadows, Sun & Moon shadows, light shafts and ground mist are all worked out at that size. The defaults render at internal scale 2, which is the next biggest cost. After that, turn down
"shadowed lights", reflections and parallax depth. If the GPU runs hot rather than slow, a frame rate limit helps most.

## NVIDIA DLSS (optional)

Off by default, and nothing DLSS-related runs until you turn it on. It needs an NVIDIA RTX GPU.

- **DLAA** (NVIDIA DLSS at the render size) takes TAA's place for a cleaner, steadier image.
- **DLSS 5 (unofficial)** runs NVIDIA's neural rendering model over the finished world: richer materials and light. It isn't
  released or supported by NVIDIA for this use, and NVIDIA lists it for RTX 50 GPUs (it has been seen working on RTX 40 too). Expect
  a few seconds' freeze when you turn it on or change Style, Preset, Intensity, Structure, Tone or Model resolution, while the model
  is built.

The game is 32-bit and DLSS is 64-bit only, so a small 64-bit helper, `d2rt.exe`, does the DLSS work on the same GPU and hands the
picture back. It starts only when you turn DLSS on and quits with the game.

**Setup**
1. Copy `d2rt.exe` and `d2rt_nvngx.dll_forwarder.dll` from the release zip next to `glide3x.dll`.
2. Put NVIDIA's `nvngx_dlss.dll` in the same folder. It isn't included here: take it from NVIDIA's
   [DLSS repository](https://github.com/NVIDIA/DLSS) (`lib/Windows_x86_64/rel/`) or from a game that ships it.
3. For DLSS 5, also put `nvngx_dlssnr.dll` there, from the DLSS 5 tool you use. It isn't included here either.
4. In game: **Ctrl+O → HD-2D → NVIDIA DLSS**. The line under the settings says whether DLSS and DLSS 5 are running, or what's
   missing. Problems are written to `d2rt.log` in the game folder.

## Ray tracing (optional)

On by default; without the requirements it stays off by itself and the screen-space effects are used. It needs **3D Depth** on, a GPU with DirectX ray tracing (DXR 1.1: NVIDIA RTX, AMD RX 6000 or newer, Intel Arc)
and `d2rt.exe` next to `glide3x.dll` (the same helper as DLSS; no NVIDIA DLLs needed for ray tracing).

The scene is the one 3D Depth already builds: every pixel's height above the ground, so characters and props stand as upright
cards and walls as planes. Each frame the helper turns that into triangles and traces real rays against them at the Effects
Resolution:

- **Shadows** for the lights that get Light Shadows (its strength and softness apply), in place of the height-buffer tracing.
- **Ambient occlusion** from rays over each surface, in place of Depth AO.
- **Global illumination**: one bounce of what the rays hit (the game's own lighting there, the dynamic lights, glowing things),
  tinted by the surface, in place of Bounced Light.
- **Reflections** on floors, of whatever stands in the scene, in place of Screen-Space Reflections.

Rays are few per pixel and averaged over frames (Accumulation) and smoothed across each surface. It is heavy: lower the Effects
Resolution or the rays first, or use a coarser Scene detail. Anything off screen isn't in the scene, so it casts and reflects
nothing.

## Known limitations

- **Glide only.** DDraw mode runs plain D2GL.
- **Perspective camera:** the game still thinks in its flat layout. Mouse picking is mapped through the camera, but ground item
  labels stay at their flat positions. The game is told to draw past its own view so the narrower far rows still reach the corners;
  if a corner ever shows empty space, **Fill Corners** zooms in until it doesn't.
- **Fake 3D:** depth, relief and parallax are reconstructed from 2D sprites and their brightness, so they're convincing rather than
  exact. Some sprites can light or shadow oddly.
- **Exiting the game** can show an "UNHANDLED EXCEPTION: ACCESS_VIOLATION" box. This happens with plain Median XL too; press Enter
  to close it.

## 🚩 Bug and crash reports

Please don't just say it crashes: without details nothing can be done. Open a [GitHub issue](https://github.com/flamacore/d2gl-mxl-hd/issues)
with your OS and GPU, what you were doing, and which HD-2D settings were on. Start the game with `-3dfx -log` and attach
`d2gl.log` plus the Diablo II log from the `logs` folder (for example `D2Debug-261210.txt`).

## How it works

D2GL replaces the game's Glide driver with OpenGL. This fork tags every sprite the game draws (floor, wall, roof, character, shadow,
glow) and remembers where it stands on the ground. A lighting pass then rebuilds a rough 3D position for each pixel from those
ground lines, finds the lights from glowing sprites, and shades, shadows and fogs the frame. The perspective camera moves each world
vertex to where a camera would see it, and every later pass maps pixels back to the game's flat layout. TAA and depth of field run on
the finished world image before the HUD is drawn.

To build it yourself: Visual Studio 2022, open `d2gl.sln`, build **Release | Win32**. After editing shaders, run
`python tools/glsl2h.py glide lighting taa` to regenerate the embedded headers.

DLSS and ray tracing run in `d2rt/`, a separate 64-bit program (MIT) that the game talks to through shared memory and shared GPU
images. To build it, get the [DLSS SDK](https://github.com/NVIDIA/DLSS), set `DLSS_SDK` to its folder and run `d2rt\build.bat` from a
normal command prompt (it finds Visual Studio itself, and compiles the ray tracing shaders in `rt.hlsl` with the Windows SDK's
`dxc`).

## Credits & legal

- HD-2D renderer by [flamacore](https://github.com/flamacore).
- **D2GL** by **Bayaraa** ([bayaraa/d2gl](https://github.com/bayaraa/d2gl)): the wrapper this is built on. Every source file keeps
  the original copyright header.
- **Median XL fork** by **GavinK88** ([GavinK88/d2gl-mxl-1.0](https://github.com/GavinK88/d2gl-mxl-1.0)) and
  **azadix** ([azadix/d2gl-mxl-1.0](https://github.com/azadix/d2gl-mxl-1.0)), with pre-1.0 MXL changes by **Pooquer**: HD text,
  motion prediction and the Median XL fixes this fork starts from.
- **SGD2FreeRes** (Mir Drualga), **D2DX** motion prediction (Bolrog), libretro slang shaders (RetroArch), GLEW, GLM, FXAA (Timothy
  Lottes), Dear ImGui (Omar Cornut), stb (Sean Barrett), MurmurHash3 (Austin Appleby), MSDF Atlas Generator (Chlumsky), Shader
  Minifier (laurentlb), SPIRV-Cross and glslang (Khronos), Detours (Microsoft).
- **NVIDIA DLSS:** `d2rt.exe` uses the NVIDIA DLSS / NGX SDK. NVIDIA, DLSS and RTX are trademarks of NVIDIA Corporation; NVIDIA's
  DLLs are not distributed here. The DLSS 5 hookup follows the community integration of the DLSS 5 model, which loads only for
  callers named like `nvngx.dll` (hence the forwarder DLL).
- The Diablo II modding community (The Phrozen Keep) and everyone who shares their mods and source code.

This project is not affiliated with or endorsed by Blizzard Entertainment or the Median XL team. _Diablo II_ is a trademark of
Blizzard Entertainment. You need your own copy of the game; no game files are distributed here.

Licensed under the [GNU GPL v3](LICENSE.md), like D2GL. Third-party licences are in [THIRD_PARTY_LICENSES.md](THIRD_PARTY_LICENSES.md).
