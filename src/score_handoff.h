#ifndef MB_SCORE_HANDOFF_H
#define MB_SCORE_HANDOFF_H

#define SCORE_HANDOFF_MARKER 0x0450
#define SCORE_HANDOFF_POINTS 0x0454

#define score_handoff_marker ((volatile unsigned char *)SCORE_HANDOFF_MARKER)
#define score_handoff_points ((volatile unsigned char *)SCORE_HANDOFF_POINTS)

#endif
