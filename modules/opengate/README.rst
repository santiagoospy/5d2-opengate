Open Gate H.264
===============

Records the full 3:2 sensor area of the 5D Mark II in Canon's own H.264
(1080p). The file stays 1920x1080, with the 1872x1240 frame squeezed
vertically; stretch the height by 1.178 in post (1920x1272).

Works by patching the SetIntermediatePassH264_1080 ENGIO table
(crop + vertical resizer) in ROM via cache patches. Nothing is written
to the camera; removing the battery restores stock behaviour.

Only for 5D Mark II firmware 2.1.2. Experimental.

:Authors: 5d2-opengate
:License: GPL
:Summary: Full-sensor 3:2 H.264 on 5D Mark II (squeezed 1080p)
