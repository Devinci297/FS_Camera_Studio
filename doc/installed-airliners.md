# Camera Studio installed airliner profiles

The December 16, 2026 inventory contains 48 MSFS 2024 profiles and 24 X-Plane 12 profiles. The 72 profiles include 4,115 editable views. See [Inventory.csv](Inventory.csv) in the recovery archive for the aircraft, matching keys, camera counts and test coverage.

## Using the profiles

1. Restart MSFS once after the module update. The X-Plane plugin loads at startup.
2. Load an aircraft and open Camera Studio. The matching set opens automatically when the editor has no unsaved profile changes. Save or revert open changes before switching aircraft. On first load in MSFS, allow the parked calibration below to finish.
3. Select **Cameras** and choose a group. For example, the Fenix has separate **Overhead**, **Pedestal**, **Instruments**, **FMS** and **Cabin windows** groups. **First officer** is under **Cockpit**. No generation step is needed.
4. Adjust a view and select **Save all changes**. Edits persist in that simulator and apply to all liveries sharing its matching key. Each Fenix engine and wingtip combination has its own profile.

Camera Studio first checks the package and variant, then the package, then an exact streamed title and finally the existing airliner type library. The X-Plane key uses the aircraft folder and the .acf file. Renaming a versioned folder or .acf can change that match. The two currently enabled X-Plane aircraft are Concorde FXP and FASST 300. The other 22 configurations stay disabled by xOrganizer until enabled there.

## Automatic first-load calibration

Each installed airliner profile learns the reference for its aircraft and variant the first time it loads. Calibration runs even with the panel closed. **Profiles** shows progress and counts for native matches, measured geometry, inferred windows, estimates and protected edits. There is no need to click **Generate**.

- In MSFS choose **Pilot** in the simulator's cockpit camera menu. **Close Pilot**, **Landing** and **Copilot** leave calibration waiting. Center head tracking, stop on the ground and set the parking brake. Release Camera Studio control if needed. The simulator must be running and unpaused. A custom forward head position can shift the result.
- After the Pilot reference settles, the in-sim view may move for up to 35 seconds. Camera Studio samples up to 48 relevant native presets and releases control back to the original Pilot view. It reads camera coordinates only. Motion, brake release, loss of control, selecting a Camera Studio view or **Profiles → Stop calibration** interrupts the sweep. Interrupted results are discarded. Use **Recalibrate** to try again or wait for a new load.
- In X-Plane the plugin uses the ACF eyepoint and center of gravity with the individual panel and window targets, without cycling cameras.
- The 72 dedicated profiles have targets for 1,729 cockpit detail views and 618 passenger views. Each target is matched by camera ID. Before the first fit, an edited position or angle excludes that view. Later edits work on top of the saved alignment. Calibration leaves names, zoom, bindings and profile files alone. It never recreates deleted views. Exterior and airport views keep their own coordinates.
- The 188 fallback types add 752 instrument targets and 208 window targets in each installation. Results are stored separately for each matching aircraft and variant. Type-only profiles without measured geometry start from dimensional estimates.
- When a current parked calibration already exists, the new aircraft references apply on load without another sweep. The module retains previous offsets for edited cameras. It also checks for renamed cameras and zoom changes before applying new airframe estimates. The saved profile controls zoom.
- **Airframe estimates** use the available drawings and aircraft dimensions. Native presets and measured geometry take priority. A native porthole can refine the height and clearance of nearby views on the same side and deck. A window with only that adjustment is labeled **inferred**. See [how the estimates work](airliner-profiles.md#airframe-estimates-in-installed-profiles).
- To repeat a measurement after an aircraft update or a bad first reading, release camera control, return to the default Pilot view and select **Profiles → Recalibrate**. Your edits stay intact. Camera Studio verifies each calibration file after saving it. If verification fails it can still use the measurement for this flight.

Each simulator's local Camera Studio store contains `fscs-targets-v1-*.json` for the original profiles, `fscs-pilot-v1-*.json` for pilot references and `fscs-fits-v1-*.json` for the view corrections. Keep the target files with the matching original profile IDs. Results are local to each simulator, aircraft, variant and profile, with separate results for exact streamed titles.

## Accuracy and limitations

- The previous live A310 passenger check covered 37 recalls in MSFS 2024, including Pilot, 24 instrument views and 12 passenger windows. The new version was tested offline against that recording. It preserved 10 native instrument matches and two portholes, used the flight deck drawings for the other 14 instrument views and aligned the 10 inferred window rays with side-elevation stations. These 24 estimates still need visual confirmation in the specific aircraft. Telemetry cannot detect obstructions or prove that an instrument is fully in frame.
- The Fenix A320 CFM SL passed 61 live position, orientation and field-of-view checks. The iniBuilds A380 RR Basic passed 57. Both sweeps ended on Pilot. The two telemetry files contain the requested and measured values. Live readback cannot detect a closed shade, a seat blocking a view or missing scenery. No screens were captured or visually inspected.
- The other Fenix and A380 variants share their respective cockpit fits. Model geometry was available for the A350, PMDG 777-300ER, FlyByWire A320neo and FASST 300. The FlyByWire fit targets the six modeled passenger panes. No-cabin presets and dedicated freighters omit passenger windows.
- The X-Plane profiles use aircraft-specific coordinate frames. Where available, cockpit control locations and local view references refine the panel framing. Window checks use the available panes, sidewalls and seat geometry. Center and surrounding rays were checked at each selected window. Some models only expose glass for this test. X-Plane views still need live review.
- The 31 streamed profiles cover 47 exact titles. After Pilot alignment the module [lists native presets](https://docs.flightsimulator.com/msfs2024/retail/programming-apis/wasm/camera-api/fscameraenumeratecameradefinitions/) and [reads their poses](https://docs.flightsimulator.com/msfs2024/retail/programming-apis/wasm/camera-api/fscameraget/) during the parked sweep. The name, position and viewing direction must identify one plausible target. Unknown or ambiguous views retain their geometry or estimated placement. Coordinate checks cannot see a blocked pane or locate an unexposed panel edge.
- The native integration tests use simulated camera responses for every installed profile. They check profile selection, camera IDs, position and field of view. Save and reload tests run in a copy of each library.

## Recovery and development

The profiles are already installed. Import individual JSON files only to restore a missing profile. Importing a second copy creates a separate profile. Keep the original library and matching Camera Studio module installed for automatic title selection. The backup folders in the project under `build/review/installed-fleet` preserve the original stores and changed plugin files.

The source data is in `assets/airliners/installed-calibrations.json`. To generate fresh JSONs with new IDs, run the following from the project root.

```sh
node tools/installed-airliners.cjs assets/airliners/installed-calibrations.json build/airliner-rebuild
node tools/build-view-targets.cjs "build/studio/Installed Airliner Profiles" build/view-targets "build/studio/Airliner Profiles"
node ui/tests/installed-airliners.test.cjs
node tools/build-a310-fixture.cjs
```

For the recorded A310 test, set `FSCS_TEST_A310` to `build/tests/a310` and run the native test executable with the filter `"A310 passenger recording"`. The fixture uses measured native readbacks from the passenger variant on MSFS build 12.2.282174.999, with fresh camera IDs generated locally.

Generate target files from the unedited exports that match the installed IDs. The depth table in `assets/airliners/view-depths.json` stores measured distances in meters. Use the target files for the corresponding simulator plus the Shared files when the original type library is installed.

The real-aircraft dimension library is documented in [Airliner profiles](airliner-profiles.md). The ES-30 estimates use the [NZ Airports infrastructure report, page 35](https://nzairports.co.nz/wp-content/uploads/2025/05/NZ-Airport-Future-Infrastructure-Requirements-FINAL-Report.pdf#page=35). Installed add-on geometry translates these measurements into the simulator's reference frame. The data contains numeric camera measurements and matching keys. It includes no aircraft meshes or textures.
