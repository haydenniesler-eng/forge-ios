#pragma once
// Lightweight OpenGL ES 3.0 compatibility shim for compiling Forge's desktop Renderer.cpp on Android.
#include <GLES3/gl3.h>
#include <GLES2/gl2ext.h>

#ifndef GL_CLAMP_TO_BORDER
#define GL_CLAMP_TO_BORDER GL_CLAMP_TO_EDGE
#endif
#ifndef GL_TEXTURE_BORDER_COLOR
#define GL_TEXTURE_BORDER_COLOR 0x1004
#endif
#ifndef GL_CLIP_DISTANCE0
#define GL_CLIP_DISTANCE0 0x3000
#endif
#ifndef GL_POLYGON_OFFSET_LINE
#define GL_POLYGON_OFFSET_LINE 0x2A02
#endif
#ifndef GL_LINE
#define GL_LINE 0x1B01
#endif
#ifndef GL_FILL
#define GL_FILL 0x1B02
#endif
#ifndef GL_PROGRAM_POINT_SIZE
#define GL_PROGRAM_POINT_SIZE 0x8642
#endif

static inline void forge_glDrawBuffer(GLenum mode) {
    GLenum m = mode;
    glDrawBuffers(1, &m);
}
#define glDrawBuffer forge_glDrawBuffer

static inline void forge_glPolygonMode(GLenum, GLenum) {}
#define glPolygonMode forge_glPolygonMode

static inline void forge_glTexParameterfv(GLenum target, GLenum pname, const GLfloat* params) {
    if (pname == GL_TEXTURE_BORDER_COLOR) return;
    glTexParameterfv(target, pname, params);
}
#define glTexParameterfv forge_glTexParameterfv

static inline void forge_glEnable(GLenum cap) {
    if (cap == GL_CLIP_DISTANCE0 || cap == GL_POLYGON_OFFSET_LINE || cap == GL_PROGRAM_POINT_SIZE) return;
    glEnable(cap);
}
#define glEnable forge_glEnable

static inline void forge_glDisable(GLenum cap) {
    if (cap == GL_CLIP_DISTANCE0 || cap == GL_POLYGON_OFFSET_LINE || cap == GL_PROGRAM_POINT_SIZE) return;
    glDisable(cap);
}
#define glDisable forge_glDisable

static inline void forge_glReadBuffer(GLenum mode) {
    if (mode == GL_NONE) { glReadBuffer(GL_NONE); }
}

// Allow Renderer.cpp's gladLoadGL check if ever referenced
typedef void (*GLADloadfunc)(void);
static inline int gladLoadGL(GLADloadfunc) { return 1; }
