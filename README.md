# EidolonVR

Explore Eidolon in first-person VR with stereo views, head tracking and the original menus, backpack and tools in your headset. Lean to look around and play with a gamepad, keyboard and mouse, or two VR controllers.

**[Download EidolonVR 1.0.0 for Windows](https://github.com/smurren/EidolonVR/releases/download/v1.0.0/EidolonVR-1.0.0-Windows.zip)** · [Release notes and checksums](https://github.com/smurren/EidolonVR/releases/tag/v1.0.0)

Choose **EidolonVR-1.0.0-Windows.zip** under Assets. The two “Source code” downloads are for developers.

EidolonVR is a free, unofficial, independent mod. You need your own copy of [Eidolon](https://store.steampowered.com/app/286140/Eidolon/). The game and SteamVR are separate requirements.

## Before you start

- Use the unmodified Windows Steam edition of Eidolon, app 286140, build 489887. Start it normally through Steam once, finish setup and close it.
- Use 64-bit Windows with .NET Framework 4.8, the game's usual prerequisites and a Direct3D 12 capable GPU. Allow at least 1.36 GB free plus room for temporary files, logs and saves.
- Start SteamVR with your headset connected and ready. In SteamVR settings, check that SteamVR is the current OpenXR runtime. The game needs 32-bit OpenXR support. Use the same GPU for the game and SteamVR.

## Installation

1. Compare the downloaded ZIP's SHA-256 with the release checksum. In PowerShell, open the download folder and run `Get-FileHash .\EidolonVR-1.0.0-Windows.zip -Algorithm SHA256`. Stop if the hashes differ.
2. Extract **all files** to a short, writable folder on a fixed local drive, such as `C:\Games\EidolonVR`. Keep it outside Steam and Program Files. Never copy a loose DLL into the original game.
3. Double-click **EidolonVR.exe**. If asked, select the Eidolon folder that contains both Binaries and UDKGame. Find it in Steam under Manage → Browse local files.
4. First launch prepares a separate game copy and builds the VR interface from your files. At the title, look straight ahead, recenter and select Play. Choose Save and Quit when finished. Wait for the game to close before backing up files.

For later sessions, start SteamVR and open the same **EidolonVR.exe**. Your VR progress is separate from the ordinary Steam game.

**Security.** This unsigned mod loads a local graphics proxy and changes game functions in memory inside the separate copy. It needs no administrator privileges or firewall exceptions. If Windows or your antivirus warns you, stop and keep the warning details. Leave protection enabled. Do not grant UDK network access or add exclusions.

## Controls

Your headset controls the view. Motion controllers operate the game's gamepad actions. There is no tracked-hand aiming. Release the controls before changing devices or returning from the dashboard. One device or controller pair owns the gamepad slot at a time.

**Recenter at the title or in play.** Face forward and press Home or F3 with the game window focused. On a gamepad or a pair of controllers with sticks, press both stick clicks within 120 ms of one another, hold for 650 ms and release. On Vive wands, hold both pad centers together.

### Keyboard, mouse and gamepads

| Action | Keyboard and mouse | Xbox / PlayStation |
|---|---|---|
| Walk or move the menu pointer | WASD or mouse | Left stick |
| Turn or look | Mouse | Right stick |
| Run | Hold left Shift or toggle with Caps Lock | Click left stick |
| Select or jump | Click to select, Space to jump | A / Cross |
| Interact or wake | E or Enter | X / Square |
| Back | Select Back | B / Circle |
| Backpack | I or B | View / SHARE (DualShock 4) or Create (DualSense) |
| Map, journal, notes | M, J, N | Select in the backpack |
| Scroll or change tools | Wheel or Up / Down | LB / RB or L1 / R1 |
| Primary action or use equipped tool | Left or right mouse button | LT / RT or L2 / R2 |
| Pause or resume | Escape | Menu / Options |

Move the pointer onto an entry before confirming. For the bow, hold and release the right trigger or right mouse button. Use a keyboard for text. Default keys include 1–4 for direct slots and F10 for Save and Quit.

### VR controllers

Use the same sticks and triggers as a gamepad. Confirm selects or jumps. Back leaves a page or changes posture. For pause, press briefly and release within 350 ms. On Sense, holding right Options is reserved for the headset.

| Controllers | Confirm / back | Interact / backpack | Previous / next | Pause and resume |
|---|---|---|---|---|
| PS VR2 Sense | Right Cross / Circle | Left Square / Triangle | L1 / R1 | Tap right Options |
| Quest / Oculus Touch | Right A / B | Left X / Y | Left / right squeeze | Left Menu |
| Valve Index | Right A / B | Left A / B | Left / right squeeze | Briefly press the left trackpad firmly, then release |
| Steam Frame | Right A / B | Right X / left View | Left / right bumper | Right Menu |
| Vive wands | Right grip / left grip | Left app menu / right pad top click | Right pad west / east click | Right app menu |
| Vive Cosmos | Right A / B | Left X / Y | Left / right shoulder | Left Menu |
| Vive Focus 3 | Right A / B | Left X / Y | Left / right squeeze | Left Menu |
| Windows Mixed Reality | Right grip / left grip | Left pad click / left menu | Right pad west / east click | Right menu |
| Pico Neo3, 4 and Ultra | Right A / B | Left X / Y | Left / right squeeze | Left Menu |

**Vive wands.** Press off-center on the left pad and drag to move or point. Slide inward for fine control. Click the left center to toggle run. Start at the right pad center and slide to turn. Start at a right pad edge for tools or the backpack, then release before choosing another zone.

**Windows Mixed Reality.** Use stick clicks to recenter. HP controllers using the HP profile follow the Touch row. Your OS and driver must already support the headset.

**Prompts and bindings.** The controller used to confirm at the title determines artwork for that session. Sense and Sony gamepads have dedicated prompts. Xbox and the native Frame layout use Xbox prompts. Other layouts can show keyboard icons. Switching devices later keeps the initial artwork. SteamVR may emulate a different controller or reserve a button. Follow the active profile, check bindings in SteamVR, or use a gamepad or keyboard if an action is unavailable.

## Saves and settings

VR saves are local. The mod does not import or update your ordinary Steam save. Close the game and manager, then back up **both Game and Profile** before changing files, particularly after a crash.

- `Game\Binaries\Win32\SaveData.bin` and `SettingsData.bin` contain live progress and settings.
- `Game\PreviousSave.bin` is a rolling backup made at launch.
- `Profile\` retains progress, settings, the backup and ownership records. Keep the entire folder together. The newest save may still be in Game after a crash. A deliberately emptied save slot stays empty.

## Updating, repair and removal

- **Update** a compatible installation by closing everything, backing up both folders and extracting the complete new player ZIP into the mod folder. Replace the supplied files together. Keep Game and Profile.
- **Repair** with EidolonVR-Manage.exe → Prepare or Repair VR. This verifies the original game and repairs the private copy, including its interface. Keep the Steam installation available.
- **Remove the game copy** with EidolonVR-Manage.exe → Remove VR Installation. This preserves Profile. Start EidolonVR.exe again to rebuild the copy and restore progress.
- **Remove everything** only after confirming your backups. Deleting the portable folder deletes its saves too.

## Compatibility and known limitations

Testing used Windows 11 and PS VR2 with the PC adapter through SteamVR. Earlier builds were played with PS VR2 Sense through SteamVR, Xbox Elite Series 2, DualShock 4 over USB and DualSense over USB and Bluetooth. The nine VR controller families above and DualShock 4 Bluetooth have software checks. The other VR families have no physical test claim. Hardware, drivers and bindings vary.

The game uses SteamVR's recommended resolution at launch. **Relaunch EidolonVR after resolution changes.** Timing follows the runtime. Earlier PS VR2 sessions at 120 Hz reached gameplay and inventory at both 4164 × 4244 and 2944 × 3000 per eye. At 90 Hz both sizes reached gameplay without inventory checks. A separate 2944 × 3000 session at 90 Hz stayed at the title. These are examples, not minimum specifications or guaranteed frame rates.

A brief loading transition, occasional stutter or audio interruption can occur. Tiny distant objects may sparkle, and the world may look softer during physical head turns. The desktop window is a preview.

## Troubleshooting

- **No VR view.** Confirm SteamVR is running and selected for OpenXR, the headset is ready and other VR applications are closed. Restart the game after restarting SteamVR.
- **Graphics or image-size error.** Close other GPU-heavy apps, lower SteamVR resolution and relaunch. The driver must also support a separate 2560 × 1440 menu image.
- **No sound or controls.** Select the game window on the desktop and release the controls. Windows can decline the startup focus request. Check the active bindings and try a short pause press and release.
- **Preparation fails.** Check disk space, folder permissions and the game version. Verify the original files through Steam, then repair the private copy. Keep unknown files safe. An interrupted preparation can leave a separate Preparing- folder.
- **Conflicting progress.** Keep both versions and back up Game and Profile before resolving any difference. Never overwrite a newer save to dismiss an error.

## Support

[Search or open a GitHub issue](https://github.com/smurren/EidolonVR/issues). Include the mod version, Windows version, headset, GPU, controller and connection type, SteamVR resolution and refresh rate, what happened and how to reproduce it. For a startup problem keep the files in `Game\VR-Session` before retrying. Logs may contain personal paths or network details. Share only relevant redacted excerpts. Do not upload game files, saves or private information.

## Source and credits

[Build from source](docs/build.md) · [Architecture](docs/architecture.md) · [License](LICENSE) · [Third-party notices](release/THIRD-PARTY-NOTICES.txt)

EidolonVR is independent of Ice Water Games, Valve, Khronos and the hardware vendors. Names and marks belong to their respective owners.

This product was not developed by, cannot be supported by and is not endorsed by Epic Games, Inc. For more information on Epic Games Unreal Development Kit (UDK) please visit www.udk.com.
