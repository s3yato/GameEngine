The data used in this project was obtained from mocap.cs.cmu.edu.
The database was created with funding from NSF EIA-0196217.

[CMU Graphics Lab](https://mocap.cs.cmu.edu/) trials 07_12 and 09_03,
via the [codepawl skeleton GLBs](https://huggingface.co/datasets/codepawl/cmu-mocap-glb/tree/main/skeleton).
The project uses derived angle curves for one stride of each trial. The [walk](https://huggingface.co/datasets/codepawl/cmu-mocap-glb/tree/main/skeleton/07_12-brisk-walk) and [run](https://huggingface.co/datasets/codepawl/cmu-mocap-glb/tree/main/skeleton/09_03-run) are aligned to left heel strike. The clips have 53 and 45 samples respectively, with 18 channels per pose.
To regenerate, run in this directory with NumPy and SciPy installed

    python3 bake.py 07_12-brisk-walk_skeleton.glb 09_03-run_skeleton.glb

The runtime does not need Python or the source GLBs.
