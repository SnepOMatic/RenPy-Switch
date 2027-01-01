/*
 * Live2DCubismCore.h — the few declarations renpy.gl2.live2dmodel needs to compile.
 *
 * Written for this port from what Ren'Py's live2dmodel.pyx uses; it is NOT the header
 * of the Cubism SDK, which isn't part of this repository. The functions themselves are
 * looked up at run time in the library the user provides (see switch_live2d.c).
 */
#ifndef SWITCH_LIVE2D_CUBISM_CORE_H
#define SWITCH_LIVE2D_CUBISM_CORE_H

#ifndef __stdcall
#define __stdcall
#endif

typedef struct csmMoc csmMoc;
typedef struct csmModel csmModel;
typedef unsigned int csmVersion;
typedef unsigned int csmMocVersion;
typedef unsigned char csmFlags;

enum { csmAlignofMoc = 64, csmAlignofModel = 16 };

/* Constant drawable flags. */
enum {
    csmBlendAdditive = 1,
    csmBlendMultiplicative = 2,
    csmIsDoubleSided = 4,
    csmIsInvertedMask = 8
};

/* Dynamic drawable flags. */
enum {
    csmIsVisible = 1,
    csmVisibilityDidChange = 2,
    csmOpacityDidChange = 4,
    csmDrawOrderDidChange = 8,
    csmRenderOrderDidChange = 16,
    csmVertexPositionsDidChange = 32
};

enum { csmMocVersion_Unknown = 0, csmMocVersion_30 = 1, csmMocVersion_33 = 2, csmMocVersion_40 = 3 };

typedef struct { float X, Y; } csmVector2;
typedef struct { float X, Y, Z, W; } csmVector4;

typedef void (*csmLogFunction)(const char *message);

#endif
