# Auto cameras

Load an aircraft and open **Auto cameras** at the top of the editor. The same tool is available from **Profiles → Generate cameras**. Opening the planner leaves the simulator view alone.

For airliners, check the proposed [real-world profile](airliner-profiles.md) or search by type code. The preset dimensions are fixed. All saved camera positions, angles and fields of view remain editable. Steps 2 and 3 apply only to **Other aircraft**.

1. Check the aircraft name, span and length in meters. The preview shows the aircraft from above with the nose up. Blue points represent exterior cameras and the amber point marks the cockpit schematically. If the aircraft has no readable outline, the preview uses a generic silhouette.
2. Correct any estimated dimensions. With no usable measurements the starting values are 12 m span and 10.8 m length. For a helicopter include the rotor envelope. The planner recalculates camera distances as you type.
3. For a custom seating position, select a cockpit view in the matching profile before opening the planner, then check **Use seat position**. The default anchor is the simulator’s pilot eyepoint. Aircraft presets keep their original offsets.
4. Expand a group to choose individual views. The standard set contains five cockpit views, four instrument views and seven exterior views. For other aircraft, a local MSFS configuration study can add up to 16 authored cockpit and instrument views.
5. **New aircraft profile** saves and opens a separate set with numbered view IDs. Existing assignments for those numbers apply to the new views. **Add to current draft** is available when the open profile matches the aircraft and can be edited. It adds new categories without changing existing view IDs or defaults. Choose **Save all changes** to keep the draft.

Select a camera and use **View in sim** to check alignment. Generic instrument views use estimated angles. Adjust position, rotation and field of view for unusual seats, overhead panels or instrument layouts. **Starred** shows quick-access views and **New** shows cameras without a saved version. The search box also accepts shortcut labels.

## Other aircraft · simulator study

- **X-Plane 12** reads the loaded ACF on a worker thread. The planner measures the flight-model footprint, including propellers and rotors, and reads the lateral seat offset. Gear positions are optional for this tool.
- **MSFS 2024** requests span, visual model radius and eye position when the aircraft loads. The radius helps estimate length when the configuration is unavailable. A local package build also scans readable aircraft configurations for dimensions and cockpit definitions. Matching uses the model and variant path. Partial measurements never count as a walkaround clearance study.
- **Both** use the simulator's camera anchors. The planner does not inspect rendered cockpit screens or detect individual switches. The dimensions describe the flight model and may differ from the visible mesh. If the aircraft changes during preview, reopen the planner.

## Local builds

For a local MSFS build, run the usual `tools/build.ps1` and `tools/package.ps1` workflow. The generated aircraft catalog belongs to that machine. Rebuild after installing aircraft to refresh authored presets. Use `-SkipAircraftStudy` on the packaging step for a portable package that relies on live measurements. Keep the generated catalog out of public packages. X-Plane reads each loaded aircraft directly.

The browser demo uses sample aircraft data. Run `node ui/tests/camera-plan.test.cjs` for geometry checks, optionally supplying ACF paths, and `node ui/tests/auto-cameras.test.cjs` for the editor workflow in headless Edge. Simulator acceptance requires a separate flight in each simulator.
