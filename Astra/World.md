# The archipelago

The shared terrain query in `world.cpp` uses east, north and altitude in metres. The seed 19440817 drives lattice heights, coastline variation, land cover and independent vegetation placement streams. Mesh construction does not consume any random numbers from the flight simulation.

| Landmark | East | North | Ground elevation |
|---|---:|---:|---:|
| Kestrel parking position | 0 | −690 | 18 m |
| North end of runway | 0 | 800 | 18 m |
| Home tideline on departure course | 0 | 1,150 | 0 m |
| East Head lighthouse foot | 1,150 | 1,450 | 62 m |
| Harbor center | −1,500 | 2,600 | −16.2 m seabed |
| North Island ridge summit | 1,390 | 6,370 | 420 m |

The runway lies on a level shelf. Fine offsets put shoulders, asphalt, rubber, patches and paint in stable depth order. The white numbers face the arriving aircraft at each end. The orange and white fabric sock on the east side streams south in the northerly wind. Follow the coast to the right for the keeper's house and road, or head northwest for the breakwaters, fishing boats, cranes and cargo ship. Across the channel the fields and stone walls follow two oblique axes across the lower western valley.

## Terrain and rendering

The terrain function combines warped elliptical basins, clipped terraces, rounded hills and an eastern ridge. Its negative heights supply coastal depth for the sea shader. Terrain normals use centered height differences. Elevation, slope and noise choose between beach, grass, crop, scrub and scree colors. Houses, walls and trees use the terrain grid's triangle diagonal when sampling their foundations.

Local tiles are 384 m square with samples every 12 m. Reduced meshes preserve the full perimeter of each tile so that adjacent levels can meet directly. Road and village tiles retain their interior heights at distance. Distant outcrops and the surrounding mountains share an 80 m grid. Additional meshes cover the runway, airfield, lighthouse, harbor and valley.

The final static geometry check counted 498 spatial cells, 1,503,677 full-detail triangles and 325,756 additional triangles for reduced detail. Seven translation groups place 13,913 copies of runway lights, fuel drums and grass clumps. Their source meshes have 356 triangles total. The ocean contributes 12,800 triangles. The renderer selects visible geometry by pass and camera, so these storage counts differ from the F3 submission count.

## Limits

Collision samples the terrain function directly. The rendered triangle mesh interpolates samples, so cliffs and distant peaks can differ from the exact height between samples. Near-ground checks use conservative boxes for major structures and sections of the breakwaters. Trees, grass, fences, rigging and other minor details are decorative. Scenery does not take damage. Dense foliage uses shaped polygon crowns with shaded leaf clusters. Individual leaves and branches are simplified. Detail changes occur at distance thresholds and can be visible during rapid passes.
