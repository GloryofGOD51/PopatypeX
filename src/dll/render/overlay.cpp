// OpenGL-слой оверлея: текстура шрифта, полное сохранение/восстановление состояния
// OpenGL игры и покадровый render(), который вызывает функции рисования из overlay_widgets.cpp.
//
// Используется классический (fixed-function) OpenGL намеренно: игра рисует через
// шейдеры, поэтому квадраты непосредственного режима с одной RGBA-текстурой не могут
// ей помешать — при условии, что всё состояние восстановлено, что render() и делает.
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

// Сбросить все накопившиеся ошибки GL (не больше 32 за раз).
void drainErrors() {
    for (int i = 0; i < 32 && glGetError() != GL_NO_ERROR; ++i) {
    }
}

// Адрес функции OpenGL по имени. В Windows: wglGetProcAddress, а если он вернул
// «неудачу» (0, 1, 2, 3 или -1) — напрямую из opengl32.dll. В тестах: eglGetProcAddress.
void* getGlProc(const char* name) {
#if defined(_WIN32)
    // По документации wglGetProcAddress сообщает о неудаче значениями 0, 1, 2, 3 или -1.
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

// Текущий GL-контекст потока (нужен, чтобы заметить, когда игра его пересоздала).
void* currentGlContext() {
#if defined(_WIN32)
    return static_cast<void*>(wglGetCurrentContext());
#else
    return static_cast<void*>(eglGetCurrentContext());
#endif
}

}  // namespace

namespace ovl {
// Указатели на функции, которых нет в GL 1.1 (заполняются в Overlay::loadProcs).
void(APIENTRY* pGlActiveTexture)(GLenum texture) = nullptr;
void(APIENTRY* pGlUseProgram)(GLuint program) = nullptr;
void(APIENTRY* pGlBlendEquation)(GLenum mode) = nullptr;
}  // namespace ovl

// ---------------------------------------------------------------------------------------------
// Помощники OpenGL
// ---------------------------------------------------------------------------------------------

// Найти функции GL 1.3/2.0 и узнать версию OpenGL. Выполняется один раз на контекст.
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

// Загрузить атлас в GL-текстуру (один раз на контекст). Состояние игры сохраняется и
// восстанавливается, чтобы игра ничего не заметила.
bool Overlay::ensureTexture() {
    if (texValid_) return true;

    // Сохранить состояние чтения пикселей (влияет на glTexImage2D) и текущую 2D-текстуру.
    GLint unpackAlignment = 4, unpackRowLength = 0, unpackSkipPixels = 0, unpackSkipRows = 0;
    GLint prevTexture = 0;
    glGetIntegerv(GL_UNPACK_ALIGNMENT, &unpackAlignment);
    glGetIntegerv(GL_UNPACK_ROW_LENGTH, &unpackRowLength);
    glGetIntegerv(GL_UNPACK_SKIP_PIXELS, &unpackSkipPixels);
    glGetIntegerv(GL_UNPACK_SKIP_ROWS, &unpackSkipRows);
    glGetIntegerv(GL_TEXTURE_BINDING_2D, &prevTexture);
    drainErrors();

    // Настроить чтение «как есть» и создать текстуру с атласом.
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

    // Вернуть игре её состояние.
    glBindTexture(GL_TEXTURE_2D, static_cast<GLuint>(prevTexture));
    glPixelStorei(GL_UNPACK_ALIGNMENT, unpackAlignment);
    glPixelStorei(GL_UNPACK_ROW_LENGTH, unpackRowLength);
    glPixelStorei(GL_UNPACK_SKIP_PIXELS, unpackSkipPixels);
    glPixelStorei(GL_UNPACK_SKIP_ROWS, unpackSkipRows);
    drainErrors();

    if (ok) {
        tex_ = id;
        texValid_ = true;
        texContext_ = currentGlContext();  // запомнить, в каком контексте создана текстура
    }
    return ok;
}

// Нарисовать кадр поверх игры. Возвращает false, если рисовать было нечего или нельзя.
bool Overlay::render(int width, int height, const OverlayFrame& frame) {
    if (!atlas_ || width <= 0 || height <= 0) return false;  // шрифта нет или размер пустой
    if (!frame.drawPanel && frame.map == nullptr && frame.players == nullptr && frame.menu == nullptr) return false;

    // Игра может пересоздать GL-контекст (настройки видео). Объекты текстур между
    // контекстами не передаются, поэтому при смене контекста начинаем заново.
    void* ctx = currentGlContext();
    if (!ctx) return false;
    if (texValid_ && ctx != texContext_) {
        texValid_ = false;
        tex_ = 0;
        procsLoaded_ = false;
    }
    loadProcs();
    if (!ensureTexture()) return false;

    // ---- СОХРАНИТЬ состояние игры ---------------------------------------------------------------
    drainErrors();
    glPushAttrib(GL_ALL_ATTRIB_BITS);  // всё состояние конвейера (кроме матриц, программы и viewport)
    const bool attribOk = (glGetError() == GL_NO_ERROR);
    if (pGlActiveTexture) pGlActiveTexture(GL_TEXTURE0);
    glMatrixMode(GL_PROJECTION);   // матрицы сохраняются по одной
    glPushMatrix();
    const bool projOk = (glGetError() == GL_NO_ERROR);
    glMatrixMode(GL_MODELVIEW);
    glPushMatrix();
    const bool modelOk = (glGetError() == GL_NO_ERROR);
    glMatrixMode(GL_TEXTURE);
    glPushMatrix();
    const bool texMatOk = (glGetError() == GL_NO_ERROR);

    // Если игра использует шейдеры — временно выключить их (вернуть конвейер fixed-function).
    GLuint prevProgram = 0;
    const bool useShaders = (pGlUseProgram != nullptr && glMajor_ >= 2);
    if (useShaders) {
        glGetIntegerv(GL_CURRENT_PROGRAM, reinterpret_cast<GLint*>(&prevProgram));
        pGlUseProgram(0);  // конвейер фиксированных функций
    }

    bool drew = false;
    if (attribOk && projOk && modelOk && texMatOk) {
        // 2D-ортопроекция в пикселях окна: (0,0) — левый верхний угол, ось Y вниз.
        glMatrixMode(GL_PROJECTION);
        glLoadIdentity();
        glOrtho(0.0, static_cast<GLdouble>(width), static_cast<GLdouble>(height), 0.0, -1.0, 1.0);  // Y вниз
        glMatrixMode(GL_MODELVIEW);
        glLoadIdentity();
        glMatrixMode(GL_TEXTURE);
        glLoadIdentity();
        setupFixedFunction();
        // К моменту показа кадра у игры может остаться произвольный viewport (проход
        // интерфейса с полями, внеэкранный буфер), из-за которого оверлей обрезался и
        // сдвигался. Поэтому рисуем по ВСЕМУ окну: viewport не входит в glPushAttrib,
        // так что сохраняем и восстанавливаем его вручную.
        GLint savedViewport[4] = {0, 0, 0, 0};
        glGetIntegerv(GL_VIEWPORT, savedViewport);
        const bool viewportDiffers = savedViewport[0] != 0 || savedViewport[1] != 0 ||
                                     savedViewport[2] != width || savedViewport[3] != height;
        if (viewportDiffers) glViewport(0, 0, static_cast<GLsizei>(width), static_cast<GLsizei>(height));
        const PlayerInfo empty;
        const PlayerInfo& info = frame.info != nullptr ? *frame.info : empty;
        // Сами функции рисования — в overlay_widgets.cpp.
        if (frame.drawPanel) drawPanel(width, height, info, frame.status, frame.error, frame.map, frame.showStale);
        if (frame.map != nullptr && frame.map->open) drawMapLabels(width, height, *frame.map, frame.showStale);
        if (frame.players != nullptr) drawArrows(width, height, info, *frame.players, frame.showStale);
        if (frame.menu != nullptr) drawMenu(width, height, frame);
        if (viewportDiffers)
            glViewport(savedViewport[0], savedViewport[1], savedViewport[2], savedViewport[3]);
        drew = true;
    }

    // ---- ВОССТАНОВИТЬ состояние игры ---------------------------------------------------------------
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
    if (attribOk) glPopAttrib();  // возвращает и режим матрицы, и активный текстурный блок
    drainErrors();
    return drew;
}
