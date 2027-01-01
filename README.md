# Voxel Heights

A small C++ voxel-terrain prototype. Each launch begins in a randomly seeded
128x128 world with a smooth, triangle-mesh landscape, flat seabeds, taller
mountains, carved voxel caves, translucent water, trees, and a third-person
blocky player. Terrain expands seamlessly as you approach the visible world
edges. The ground is a height field of real, individually shaded triangles;
triangle heights are also used for player ground collision. Voxels are used
for cave interiors, not for the landscape surface.

## Build and run

Requirements: a C++17 compiler, CMake, SDL2, and OpenGL with GLU.

```sh
cmake -S . -B build
cmake --build build
./build/voxel_heights
```

## Menus and controls

- **Main menu**: select Play, Settings, or Quit
- **Pause**: press **Escape**; press **Escape** again to resume
- **Menu navigation**: mouse or **Up/Down**, then **Enter**
- **Settings**: cycle render distance (Low/Medium/High) or toggle fullscreen;
  terrain chunks are cached for faster rendering. Windowed mode keeps a 4:3
  aspect ratio, and fullscreen uses a centered 4:3 view with black side bars.

- **WASD**: move relative to the camera (slower while swimming)
- **Mouse**: look around (captured and locked while playing)
- **Space**: jump on land; swim up underwater
- **Left/Right Ctrl**: dive underwater
- **Alt+1**: show/hide performance and world debug information
- **Alt+2**: rebuild the world around the player
- **Alt+3**: discard the current world and generate another

Your air refills at the surface and drains while your head is underwater. The
air meter appears while submerged; reaching empty causes drowning damage, so
swim back to the surface with Space. Health is displayed on screen; drowning
depletes it and respawns you when it reaches zero. Solid terrain, cave walls,
and tree trunks block player movement. Hold **Ctrl** to dive to the seabed or
into caves. Underwater terrain gets darker with depth, and underwater fog tints
the view. Trees populate suitable areas of the landscape, and daylight changes
as the day/night cycle advances.
