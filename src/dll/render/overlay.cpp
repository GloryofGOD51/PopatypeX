// The overlay's OpenGL layer: the font texture, the full save/restore of the game's
// GL state and the per-frame render() that drives the painters in overlay_widgets.cpp.
//
// Classic (fixed-function) OpenGL is used on purpose: the game renders through
// shaders, so immediate-mode quads with one RGBA texture cannot interfere with it as
// long as every piece of state is restored - which render() does.
#include "render/overlay.h"

#include <cstdio>
#include <cstdlib>
#include <cstring>

#include "game/mapbridge.h"
#include "game/playerlist.h"
#include "ui/menu.h"
#include "render/overlay_internal.h"

#include "render/gl_platform.h"
#include "core/log.h"

namespace {

using ovl::pGlActiveTexture;
using ovl::pGlBlendEquation;
using ovl::pGlUseProgram;

void drainErrors() {
    for (int i = 0; i < 32 && glGetError() != GL_NO_ERROR; ++i) {
    }
}

void* getGlProc(const char* name) {
#if defined(_WIN32)
    // wglGetProcAddress documents failure as 0, 1, 2, 3 or -1.
    const void* v = reinterpret_cast<const void*>(wglGetProcAddress(name));
    if (!v || v == reinterpret_cast<const void*>((intptr_t)1) || v == reinterpret_cast<const void*>((intptr_t)2) ||
        v == reinterpret_cast<const void*>((intptr_t)3) || v == reinterpret_cast<const void*>((intptr_t)-1)) {
        HMODULE gl = GetModuleHandleW(L"opengl32.dll");
        v = gl ? reinterpret_cast<const void*>(GetProcAddress(gl, name)) : nullptr;
    }
    return const_cast<void*>(v);
#else
    return reinterpret_cast<void*>(eglGetProcAddress(name));
#endif
}

void* currentGlContext() {
#if defined(_WIN32)
    return static_cast<void*>(wglGetCurrentContext());
#else
    return static_cast<void*>(eglGetCurrentContext());
#endif
}

}  // namespace

namespace ovl {
void(APIENTRY* pGlActiveTexture)(GLenum texture) = nullptr;
void(APIENTRY* pGlUseProgram)(GLuint program) = nullptr;
void(APIENTRY* pGlBlendEquation)(GLenum mode) = nullptr;
}  // namespace ovl

// ---------------------------------------------------------------------------------------------
// OpenGL helpers
// ---------------------------------------------------------------------------------------------

void Overlay::loadProcs() {
    if (procsLoaded_) return;
    pGlActiveTexture = reinterpret_cast<decltype(pGlActiveTexture)>(getGlProc("glActiveTexture"));
    pGlUseProgram = reinterpret_cast<decltype(pGlUseProgram)>(getGlProc("glUseProgram"));
    pGlBlendEquation = reinterpret_cast<decltype(pGlBlendEquation)>(getGlProc("glBlendEquation"));
    const GLubyte* ver = glGetString(GL_VERSION);
    int major = 0, minor = 0;
    if (ver) sscanf(reinterpret_cast<const char*>(ver), "%d.%d", &major, &minor);
    glMajor_ = major;
    procsLoaded_ = true;
}

bool Overlay::ensureTexture() {
    if (texValid_) return true;

    // Save the pixel-store state that affects glTexImage2D and the current 2D binding.
    GLint unpackAlignment = 4, unpackRowLength = 0, unpackSkipPixels = 0, unpackSkipRows = 0;
    GLint prevTexture = 0;
    glGetIntegerv(GL_UNPACK_ALIGNMENT, &unpackAlignment);
    glGetIntegerv(GL_UNPACK_ROW_LENGTH, &unpackRowLength);
    glGetIntegerv(GL_UNPACK_SKIP_PIXELS, &unpackSkipPixels);
    glGetIntegerv(GL_UNPACK_SKIP_ROWS, &unpackSkipRows);
    glGetIntegerv(GL_TEXTURE_BINDING_2D, &prevTexture);
    drainErrors();

    glPixelStorei(GL_UNPACK_ALIGNMENT, 1);
    glPixelStorei(GL_UNPACK_ROW_LENGTH, 0);
    glPixelStorei(GL_UNPACK_SKIP_PIXELS, 0);
    glPixelStorei(GL_UNPACK_SKIP_ROWS, 0);

    GLuint id = 0;
    glGenTextures(1, &id);
    glBindTexture(GL_TEXTURE_2D, id);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
    glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA, atlasW_, atlasH_, 0, GL_RGBA, GL_UNSIGNED_BYTE, atlas_);
    const bool ok = (glGetError() == GL_NO_ERROR) && id != 0;
    if (!ok && id) glDeleteTextures(1, &id);

    glBindTexture(GL_TEXTURE_2D, static_cast<GLuint>(prevTexture));
    glPixelStorei(GL_UNPACK_ALIGNMENT, unpackAlignment);
    glPixelStorei(GL_UNPACK_ROW_LENGTH, unpackRowLength);
    glPixelStorei(GL_UNPACK_SKIP_PIXELS, unpackSkipPixels);
    glPixelStorei(GL_UNPACK_SKIP_ROWS, unpackSkipRows);
    drainErrors();

    if (ok) {
        tex_ = id;
        texValid_ = true;
        texContext_ = currentGlContext();
    }
    return ok;
}

bool Overlay::render(int width, int height, const OverlayFrame& frame) {
    if (!atlas_ || width <= 0 || height <= 0) return false;
    if (!frame.drawPanel && frame.map == nullptr && frame.players == nullptr && frame.menu == nullptr) return false;

    // The game may recreate its GL context (video settings). Texture objects are not
    // shared between contexts, so start over when the context changes.
    void* ctx = currentGlContext();
    if (!ctx) return false;
    if (texValid_ && ctx != texContext_) {
        texValid_ = false;
        tex_ = 0;
        procsLoaded_ = false;
    }
    loadProcs();
    if (!ensureTexture()) return false;

    // ---- save the game's state ---------------------------------------------------------------
    drainErrors();
    glPushAttrib(GL_ALL_ATTRIB_BITS);
    const bool attribOk = (glGetError() == GL_NO_ERROR);
    if (pGlActiveTexture) pGlActiveTexture(GL_TEXTURE0);
    glMatrixMode(GL_PROJECTION);
    glPushMatrix();
    const bool projOk = (glGetError() == GL_NO_ERROR);
    glMatrixMode(GL_MODELVIEW);
    glPushMatrix();
    const bool modelOk = (glGetError() == GL_NO_ERROR);
    glMatrixMode(GL_TEXTURE);
    glPushMatrix();
    const bool texMatOk = (glGetError() == GL_NO_ERROR);

    GLuint prevProgram = 0;
    const bool useShaders = (pGlUseProgram != nullptr && glMajor_ >= 2);
    if (useShaders) {
        glGetIntegerv(GL_CURRENT_PROGRAM, reinterpret_cast<GLint*>(&prevProgram));
        pGlUseProgram(0);  // fixed-function pipeline
    }

    bool drew = false;
    if (attribOk && projOk && modelOk && texMatOk) {
        glMatrixMode(GL_PROJECTION);
        glLoadIdentity();
        glOrtho(0.0, static_cast<GLdouble>(width), static_cast<GLdouble>(height), 0.0, -1.0, 1.0);  // y down
        glMatrixMode(GL_MODELVIEW);
        glLoadIdentity();
        glMatrixMode(GL_TEXTURE);
        glLoadIdentity();
        setupFixedFunction();
        // The game's render passes leave an arbitrary viewport active at swap time
        // (letterboxed UI pass, offscreen buffer), which clipped and shifted the
        // overlay. Draw over the WHOLE window instead - the viewport is not part of
        // glPushAttrib, so it is saved and restored by hand.
        GLint savedViewport[4] = {0, 0, 0, 0};
        glGetIntegerv(GL_VIEWPORT, savedViewport);
        const bool viewportDiffers = savedViewport[0] != 0 || savedViewport[1] != 0 ||
                                     savedViewport[2] != width || savedViewport[3] != height;
        if (viewportDiffers) glViewport(0, 0, static_cast<GLsizei>(width), static_cast<GLsizei>(height));
        const PlayerInfo empty;
        const PlayerInfo& info = frame.info != nullptr ? *frame.info : empty;
        if (frame.drawPanel) drawPanel(width, height, info, frame.status, frame.error, frame.map, frame.showStale);
        if (frame.map != nullptr && frame.map->open) drawMapLabels(width, height, *frame.map, frame.showStale);
        if (frame.players != nullptr) drawArrows(width, height, info, *frame.players, frame.showStale);
        if (frame.menu != nullptr) drawMenu(width, height, frame);
        if (viewportDiffers)
            glViewport(savedViewport[0], savedViewport[1], savedViewport[2], savedViewport[3]);
        drew = true;
    }

    // ---- restore the game's state ---------------------------------------------------------------
    if (useShaders) pGlUseProgram(prevProgram);
    if (pGlActiveTexture) pGlActiveTexture(GL_TEXTURE0);
    if (texMatOk) {
        glMatrixMode(GL_TEXTURE);
        glPopMatrix();
    }
    if (modelOk) {
        glMatrixMode(GL_MODELVIEW);
        glPopMatrix();
    }
    if (projOk) {
        glMatrixMode(GL_PROJECTION);
        glPopMatrix();
    }
    if (attribOk) glPopAttrib();  // also restores the matrix mode and the active texture unit
    drainErrors();
    return drew;
}
