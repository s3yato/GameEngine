Walker.glb uses the [MPFB avatar](https://github.com/met4citizen/TalkingHead/blob/main/avatars/mpfb.glb)
by the TalkingHead project, [CC0](https://creativecommons.org/publicdomain/zero/1.0/).
The repack keeps the original skeleton and embedded colour maps. Unused facial
targets, geometry and normal maps are omitted by Tools/build_pedestrian.py.
The offline build uses meshoptimizer 0.23.0 with normals and UVs to reduce
the four meshes from 33,008 to 9,601 triangles. No Node dependency at runtime.

Walk.inc contains the derived joint angles for trial 07_12 from Assets/Motion.
The data used in this project was obtained from mocap.cs.cmu.edu.
The database was created with funding from NSF EIA-0196217.
