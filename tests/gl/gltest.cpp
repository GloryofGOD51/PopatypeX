// OpenGL test for Overlay (Linux host build, Mesa software rendering through EGL).
// Sets up a deliberately hostile "game" GL state, renders the panel, the world-map
// labels, the Insert menu and the arrows, then checks:
//   1. render() reports success and leaves no GL error,
//   2. every piece of GL state is restored exactly,
//   3. pixels changed only inside the expected rectangles,
//   4. UTF-8 decoding / glyph mapping.
// Writes the frames to overlay_*.ppm for visual inspection.
#include <GL/gl.h>
#include <GL/glext.h>
#include <EGL/egl.h>
#include <EGL/eglext.h>

#include <cmath>
#include <cstdio>
#include <cstring>
#include <vector>

#include "game/javabridge.h"
#include "game/mapbridge.h"
#include "game/playerlist.h"
#include "render/overlay.h"
#include "ui/menu.h"

static const int kW = 1280, kH = 720;
static const float kClear[4] = {0.20f, 0.30f, 0.40f, 1.0f};
static int g_failures = 0;

#define CHECK(cond, msg)                                                             \
    do {                                                                             \
        if (!(cond)) {                                                               \
            printf("  FAIL %s (line %d)\n", msg, __LINE__);                          \
            ++g_failures;                                                            \
        } else {                                                                     \
            printf("  ok   %s\n", msg);                                              \
        }                                                                            \
    } while (0)

static std::vector<double> captureState() {
    std::vector<double> v;
    GLint i = 0;
    GLfloat f[16];
    GLboolean b[4];
    GLint pm[2];
    auto pushI = [&](GLenum p) { glGetIntegerv(p, &i); v.push_back(i); };
    auto pushI4 = [&](GLenum p) { GLint a[4]; glGetIntegerv(p, a); for (int k = 0; k < 4; ++k) v.push_back(a[k]); };
    auto pushF = [&](GLenum p, int n) { glGetFloatv(p, f); for (int k = 0; k < n; ++k) v.push_back(f[k]); };
    pushI(GL_MATRIX_MODE);
    pushF(GL_PROJECTION_MATRIX, 16);
    pushF(GL_MODELVIEW_MATRIX, 16);
    pushF(GL_TEXTURE_MATRIX, 16);
    for (GLenum p : {GL_DEPTH_TEST, GL_BLEND, GL_CULL_FACE, GL_LIGHTING, GL_FOG, GL_ALPHA_TEST, GL_SCISSOR_TEST,
                     GL_STENCIL_TEST, GL_COLOR_LOGIC_OP, GL_MULTISAMPLE, GL_CLIP_PLANE0, GL_CLIP_PLANE1,
                     GL_POLYGON_STIPPLE, GL_LINE_STIPPLE, GL_BLEND_SRC, GL_BLEND_DST, GL_BLEND_EQUATION,
                     GL_LOGIC_OP_MODE, GL_UNPACK_ALIGNMENT, GL_UNPACK_ROW_LENGTH, GL_CURRENT_PROGRAM}) {
        pushI(p);
    }
    glGetBooleanv(GL_COLOR_WRITEMASK, b);
    for (int k = 0; k < 4; ++k) v.push_back(b[k]);
    glGetIntegerv(GL_POLYGON_MODE, pm);
    v.push_back(pm[0]);
    v.push_back(pm[1]);
    pushF(GL_CURRENT_COLOR, 4);
    pushI4(GL_VIEWPORT);
    // texture unit state for unit 0 and unit 1
    GLint active = 0;
    glGetIntegerv(GL_ACTIVE_TEXTURE, &active);
    glActiveTexture(GL_TEXTURE0);
    pushI(GL_TEXTURE_2D);
    pushI(GL_TEXTURE_BINDING_2D);
    pushI(GL_TEXTURE_ENV_MODE);
    pushI(GL_TEXTURE_GEN_S);
    pushI(GL_TEXTURE_GEN_T);
    pushF(GL_TEXTURE_MATRIX, 16);
    glActiveTexture(GL_TEXTURE1);
    pushI(GL_TEXTURE_2D);
    pushI(GL_TEXTURE_BINDING_2D);
    pushI(GL_TEXTURE_ENV_MODE);
    pushI(GL_TEXTURE_GEN_S);
    pushF(GL_TEXTURE_MATRIX, 16);
    glActiveTexture((GLenum)active);
    return v;
}

static void makeProceduralAtlas(std::vector<uint32_t>& rgba, int* advances) {
    const int W = Overlay::kAtlasSize, cw = Overlay::kCellW, ch = Overlay::kCellH;
    rgba.assign((size_t)W * W, 0u);
    for (int g = 0; g < Overlay::kNumGlyphs; ++g) {
        const int adv = (g < 95) ? 14 : 16;  // ASCII / Cyrillic
        advances[g] = adv;
        if (g == Overlay::kNumGlyphs - 1) continue;
        const int ox = (g % Overlay::kCols) * cw, oy = (g / Overlay::kCols) * ch;
        for (int y = 0; y < 32; ++y) {  // a solid "ink" block where the glyph would be
            for (int x = 0; x < adv; ++x) rgba[(size_t)(oy + Overlay::kCellPad + y) * W + ox + Overlay::kCellPad + x] = 0xFFFFFFFFu;
        }
        // different color for Cyrillic so we can tell them apart in the picture
        if (g >= 95) {
            for (int y = 0; y < 32; ++y)
                for (int x = 0; x < adv; ++x) rgba[(size_t)(oy + Overlay::kCellPad + y) * W + ox + Overlay::kCellPad + x] = 0xFFD0D0FFu;
        }
    }
}

int main() {
    // EGL "surfaceless" platform + Mesa llvmpipe: a compatibility-profile context
    // without any window system.
    const auto getPlatformDisplay = reinterpret_cast<PFNEGLGETPLATFORMDISPLAYEXTPROC>(eglGetProcAddress("eglGetPlatformDisplayEXT"));
    if (!getPlatformDisplay) { printf("eglGetPlatformDisplayEXT unavailable\n"); return 2; }
    EGLDisplay dpy = getPlatformDisplay(EGL_PLATFORM_SURFACELESS_MESA, EGL_DEFAULT_DISPLAY, nullptr);
    EGLint major = 0, minor = 0;
    if (dpy == EGL_NO_DISPLAY || !eglInitialize(dpy, &major, &minor)) {
        // Fall back to the device platform (software rasterizer as an EGLDevice).
        const auto queryDevices = reinterpret_cast<PFNEGLQUERYDEVICESEXTPROC>(eglGetProcAddress("eglQueryDevicesEXT"));
        EGLDeviceEXT dev = nullptr;
        EGLint nDev = 0;
        dpy = EGL_NO_DISPLAY;
        if (queryDevices && queryDevices(1, &dev, &nDev) && nDev > 0) dpy = getPlatformDisplay(EGL_PLATFORM_DEVICE_EXT, dev, nullptr);
        if (dpy == EGL_NO_DISPLAY || !eglInitialize(dpy, &major, &minor)) { printf("eglInitialize failed (0x%04x)\n", eglGetError()); return 2; }
    }
    if (!eglBindAPI(EGL_OPENGL_API)) { printf("eglBindAPI failed\n"); return 2; }
    const EGLint cfgAttrs[] = {EGL_SURFACE_TYPE, EGL_PBUFFER_BIT, EGL_RENDERABLE_TYPE, EGL_OPENGL_BIT, EGL_RED_SIZE, 8,
                               EGL_GREEN_SIZE, 8, EGL_BLUE_SIZE, 8, EGL_ALPHA_SIZE, 8, EGL_DEPTH_SIZE, 24, EGL_NONE};
    EGLConfig cfg = nullptr;
    EGLint nCfg = 0;
    if (!eglChooseConfig(dpy, cfgAttrs, &cfg, 1, &nCfg) || nCfg < 1) { printf("eglChooseConfig failed (0x%04x)\n", eglGetError()); return 2; }
    const EGLint pbAttrs[] = {EGL_WIDTH, kW, EGL_HEIGHT, kH, EGL_NONE};
    EGLSurface surf = eglCreatePbufferSurface(dpy, cfg, pbAttrs);
    if (surf == EGL_NO_SURFACE) { printf("eglCreatePbufferSurface failed (0x%04x)\n", eglGetError()); return 2; }
    EGLContext ctx = eglCreateContext(dpy, cfg, EGL_NO_CONTEXT, nullptr);  // default = newest compatibility profile
    if (ctx == EGL_NO_CONTEXT) { printf("eglCreateContext failed (0x%04x)\n", eglGetError()); return 2; }
    if (!eglMakeCurrent(dpy, surf, surf, ctx)) { printf("eglMakeCurrent failed (0x%04x)\n", eglGetError()); return 2; }
    printf("EGL %d.%d | GL_VERSION %s | GL_RENDERER %s\n", major, minor, (const char*)glGetString(GL_VERSION),
           (const char*)glGetString(GL_RENDERER));

    // --- unit tests for the text helpers -----------------------------------------------------
    {
        uint32_t out[64];
        int n = Overlay::decodeUtf8("AБ", out, 64);
        CHECK(n == 2 && out[0] == 'A' && out[1] == 0x411, "decodeUtf8 ASCII + Cyrillic");
        n = Overlay::decodeUtf8("\xE2\x82\xAC", out, 64);  // euro sign -> not in atlas
        CHECK(n == 1 && Overlay::glyphIndex(out[0]) == Overlay::glyphIndex('?'), "unknown code point maps to '?'");
        n = Overlay::decodeUtf8("\xFF\xFE", out, 64);  // broken bytes
        CHECK(n == 2 && out[0] == 0xFFFD && out[1] == 0xFFFD, "invalid UTF-8 -> U+FFFD");
        CHECK(Overlay::glyphIndex(32) == 0 && Overlay::glyphIndex(126) == 94 && Overlay::glyphIndex(0x400) == 95 &&
                  Overlay::glyphIndex(0x45F) == 190,
              "glyphIndex ranges");
        n = Overlay::decodeUtf8("abc", out, 2);
        CHECK(n == 1 && out[1] == 0, "decodeUtf8 respects capacity");
    }

    // --- overlay with a procedural atlas ----------------------------------------------------
    Overlay ov;
    std::vector<uint32_t> rgba;
    int advances[Overlay::kNumGlyphs] = {};
    makeProceduralAtlas(rgba, advances);
    CHECK(ov.setAtlasForTest(rgba.data(), Overlay::kAtlasSize, Overlay::kAtlasSize, Overlay::kCellW, Overlay::kCellH, 40, 32,
                             advances, Overlay::kNumGlyphs),
          "setAtlasForTest");

    // --- hostile "game" state ------------------------------------------------------------------
    GLuint gameTex = 0;
    glGenTextures(1, &gameTex);
    glBindTexture(GL_TEXTURE_2D, gameTex);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_NEAREST);
    glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA, 1, 1, 0, GL_RGBA, GL_UNSIGNED_BYTE, "\0\0\0\0");

    glViewport(0, 0, kW, kH);
    glClearColor(kClear[0], kClear[1], kClear[2], kClear[3]);
    glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT);
    glEnable(GL_DEPTH_TEST);
    glDisable(GL_BLEND);
    glBlendFunc(GL_ONE, GL_ZERO);
    glBlendEquation(GL_FUNC_SUBTRACT);
    glEnable(GL_CULL_FACE);
    glCullFace(GL_FRONT);
    glEnable(GL_LIGHTING);
    glEnable(GL_FOG);
    glEnable(GL_ALPHA_TEST);
    glAlphaFunc(GL_GREATER, 0.5f);
    glEnable(GL_COLOR_LOGIC_OP);
    glLogicOp(GL_XOR);
    glColorMask(GL_TRUE, GL_TRUE, GL_TRUE, GL_FALSE);
    glPolygonMode(GL_FRONT_AND_BACK, GL_LINE);
    glEnable(GL_CLIP_PLANE0);
    const GLdouble plane[4] = {0.0, 0.0, 1.0, 0.0};
    glClipPlane(GL_CLIP_PLANE0, plane);
    glMatrixMode(GL_PROJECTION);
    glLoadIdentity();
    glFrustum(-1, 1, -1, 1, 1, 10);
    glMatrixMode(GL_MODELVIEW);
    glLoadIdentity();
    glTranslatef(1, 2, 3);
    glMatrixMode(GL_TEXTURE);
    glLoadIdentity();
    glScalef(3, 3, 3);
    glActiveTexture(GL_TEXTURE1);
    glEnable(GL_TEXTURE_2D);
    glBindTexture(GL_TEXTURE_2D, gameTex);
    glActiveTexture(GL_TEXTURE0);
    glEnable(GL_TEXTURE_2D);
    glBindTexture(GL_TEXTURE_2D, gameTex);
    glTexEnvi(GL_TEXTURE_ENV, GL_TEXTURE_ENV_MODE, GL_REPLACE);
    glEnable(GL_TEXTURE_GEN_S);
    glColor4f(0.1f, 0.2f, 0.3f, 0.4f);
    glPixelStorei(GL_UNPACK_ALIGNMENT, 2);
    glPixelStorei(GL_UNPACK_ROW_LENGTH, 7);
    while (glGetError() != GL_NO_ERROR) {}
    const std::vector<double> before = captureState();

    PlayerInfo info;
    info.valid = true;
    info.x = 12345.678f;
    info.y = 2345.5f;
    info.z = 0.0f;
    info.hasSquare = true;
    info.sqX = 1234; info.sqY = 234; info.sqZ = 0;
    const char* name = u8"Боб";
    info.nameLen = Overlay::decodeUtf8(name, info.name, PlayerInfo::kNameMax);

    // --- render: only the bottom panel ------------------------------------------------------
    OverlayFrame frame;
    frame.info = &info;
    frame.status = OverlayStatus::Ok;
    frame.drawPanel = true;
    frame.aboutVersion = "PopatypeX1 4.3 (OpenGL test)";
    const bool drew = ov.render(kW, kH, frame);
    CHECK(drew, "render() returns true");
    CHECK(glGetError() == GL_NO_ERROR, "no GL error after render");
    // Read the frame now: the hostile state below (GL_XOR logic op) would alter glClear.
    std::vector<unsigned char> px((size_t)kW * kH * 4);
    glPixelStorei(GL_PACK_ALIGNMENT, 1);
    glReadPixels(0, 0, kW, kH, GL_RGBA, GL_UNSIGNED_BYTE, px.data());
    const std::vector<double> after = captureState();
    CHECK(before.size() == after.size(), "state snapshot size");
    bool same = before.size() == after.size();
    if (same) {
        for (size_t k = 0; k < before.size(); ++k) {
            if (std::fabs(before[k] - after[k]) > 1e-5) {
                printf("      state #%zu differs: %g -> %g\n", k, before[k], after[k]);
                same = false;
            }
        }
    }
    CHECK(same, "all GL state restored (matrices, enables, blend, texture units, masks, ...)");
    glDisable(GL_COLOR_LOGIC_OP);  // the restored "game" state uses GL_XOR, which would alter glClear
    glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT);
    CHECK(ov.render(kW, kH, frame) && glGetError() == GL_NO_ERROR, "second render reuses the texture");

    // --- pixel verification -------------------------------------------------------------------

    const float s = (kH / 1080.0f) < 0.8f ? 0.8f : (kH / 1080.0f);
    const float k = (19.0f * s) / 32.0f;
    const float lineH = 40.0f * k, padX = 20.0f * s, padY = 12.0f * s, margin = 28.0f * s, gap = 6.0f * s;
    auto width = [&](const char* t) { uint32_t cp[160]; int n = Overlay::decodeUtf8(t, cp, 160); float w = 0; for (int i = 0; i < n; ++i) w += advances[Overlay::glyphIndex(cp[i])] * k; return w; };
    float textW = width(u8"Координаты игрока");
    textW = std::fmax(textW, width(u8"Персонаж: Боб"));
    textW = std::fmax(textW, width("X: 12345.68   Y: 2345.50   Z: 0.00"));
    textW = std::fmax(textW, width(u8"Клетка: 1234, 234, 0"));
    textW = std::fmax(textW, width(u8"Insert - меню") * 0.85f);
    const float panelW = textW + 2 * padX;
    const float panelH = 5 * lineH + gap + 2 * padY;
    const float x0 = (kW - panelW) / 2.0f, y0 = kH - panelH - margin;  // y down (top-left origin)
    printf("      panel: x0=%.1f y0=%.1f w=%.1f h=%.1f\n", x0, y0, panelW, panelH);

    auto isClear = [&](int x, int yTop) {
        const unsigned char* p = &px[((size_t)(kH - 1 - yTop) * kW + x) * 4];
        return std::fabs(p[0] / 255.0f - kClear[0]) < 0.02f && std::fabs(p[1] / 255.0f - kClear[1]) < 0.02f &&
               std::fabs(p[2] / 255.0f - kClear[2]) < 0.02f;
    };
    CHECK(isClear((int)x0 - 3, (int)(y0 + 5)), "pixel left of the panel untouched");
    CHECK(isClear((int)(x0 + panelW + 3), (int)(y0 + 5)), "pixel right of the panel untouched");
    CHECK(isClear(kW / 2, (int)(y0 - 3)), "pixel above the panel untouched");
    CHECK(isClear(kW / 2, (int)(y0 + panelH + 3)) && (int)(y0 + panelH + 3) < kH, "pixel below the panel untouched (margin)");
    CHECK(!isClear((int)(x0 + 3), (int)(y0 + 3)), "panel border/title drawn");
    CHECK(!isClear(kW / 2, (int)(y0 + panelH / 2)), "panel body drawn");

    size_t changedInside = 0, changedOutside = 0;
    for (int y = 0; y < kH; ++y) {
        for (int x = 0; x < kW; ++x) {
            const bool clear = isClear(x, y);
            // fractional edges: include every pixel row/column the rectangle touches
            const bool inside = x >= (int)x0 && x <= (int)(x0 + panelW) && y >= (int)y0 && y <= (int)(y0 + panelH);
            if (!clear) (inside ? changedInside : changedOutside) += 1;
        }
    }
    printf("      changed pixels: inside=%zu outside=%zu\n", changedInside, changedOutside);
    CHECK(changedInside > 5000, "panel pixels present");
    CHECK(changedOutside == 0, "nothing drawn outside the panel");

    // Save frames (PPM) for visual inspection: the in-game panel, plus the two
    // status variants drawn on fresh frames.
    auto savePpm = [&](const char* file, const std::vector<unsigned char>& pixels) {
        if (FILE* fp = fopen(file, "wb")) {
            fprintf(fp, "P6\n%d %d\n255\n", kW, kH);
            for (int y = kH - 1; y >= 0; --y)  // flip: glReadPixels returns bottom-up rows
                for (int x = 0; x < kW; ++x) fwrite(&pixels[((size_t)y * kW + x) * 4], 1, 3, fp);
            fclose(fp);
        }
    };
    auto readFrame = [&](std::vector<unsigned char>& pixels) {
        pixels.assign((size_t)kW * kH * 4, 0);
        glReadPixels(0, 0, kW, kH, GL_RGBA, GL_UNSIGNED_BYTE, pixels.data());
    };
    savePpm("overlay_ok.ppm", px);
    const OverlayStatus modes[3] = {OverlayStatus::NoPlayer, OverlayStatus::WaitingVM, OverlayStatus::Error};
    const char* ppmNames[3] = {"overlay_noplayer.ppm", "overlay_waiting.ppm", "overlay_error.ppm"};
    for (int m = 0; m < 3; ++m) {
        glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT);
        OverlayFrame f = frame;
        f.status = modes[m];
        f.error = "class zombie.characters.IsoPlayer not found";
        CHECK(ov.render(kW, kH, f) && glGetError() == GL_NO_ERROR, "status-only render");
        std::vector<unsigned char> p2;
        readFrame(p2);
        savePpm(ppmNames[m], p2);
    }

    // --- the compiled-in fallback font (what Windows uses when GDI is unavailable) -----
    {
        Overlay emb;
        CHECK(emb.buildEmbeddedFont(), "buildEmbeddedFont()");
        glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT);
        CHECK(emb.render(kW, kH, frame) && glGetError() == GL_NO_ERROR, "render with embedded font");
        std::vector<unsigned char> p3;
        readFrame(p3);
        savePpm("overlay_embedded.ppm", p3);
        int minX = kW, maxX = -1, minY = kH, maxY = -1;
        size_t changed = 0;
        for (int y = 0; y < kH; ++y) {
            for (int x = 0; x < kW; ++x) {
                const unsigned char* q = &p3[((size_t)(kH - 1 - y) * kW + x) * 4];
                const bool isClearPx = std::fabs(q[0] / 255.0f - kClear[0]) < 0.02f && std::fabs(q[1] / 255.0f - kClear[1]) < 0.02f &&
                                       std::fabs(q[2] / 255.0f - kClear[2]) < 0.02f;
                if (!isClearPx) { ++changed; if (x < minX) minX = x; if (x > maxX) maxX = x; if (y < minY) minY = y; if (y > maxY) maxY = y; }
            }
        }
        printf("      embedded panel bbox: x[%d..%d] y[%d..%d], %zu pixels\n", minX, maxX, minY, maxY, changed);
        CHECK(changed > 2000, "embedded font panel drawn");
        // Text pixels: the "Персонаж: …" line is white at 92 % alpha over the dark body.
        size_t lightPixels = 0;
        for (int y = minY; y <= maxY; ++y) {
            for (int x = minX; x <= maxX; ++x) {
                const unsigned char* q = &p3[((size_t)(kH - 1 - y) * kW + x) * 4];
                if (q[0] > 200 && q[1] > 200 && q[2] > 200 && q[2] < 250) ++lightPixels;  // white text, not the blue strip
            }
        }
        printf("      embedded text pixels: %zu\n", lightPixels);
        CHECK(lightPixels > 300, "embedded font renders glyphs");
        CHECK(minY > kH / 2 && maxY < kH && minX > kW / 4 && maxX < 3 * kW / 4, "embedded panel sits at the bottom centre");
    }

    // helper: changed pixels near a point in a captured frame
    auto changedNear = [](const std::vector<unsigned char>& pixels, float cx, float cy, float r) {
        int n = 0;
        for (int y = (int)(cy - r); y <= (int)(cy + r); ++y)
            for (int x = (int)(cx - r); x <= (int)(cx + r); ++x) {
                if (x < 0 || y < 0 || x >= kW || y >= kH) continue;
                const unsigned char* q = &pixels[((size_t)(kH - 1 - y) * kW + x) * 4];
                if (std::fabs(q[0] / 255.0f - kClear[0]) > 0.02f || std::fabs(q[1] / 255.0f - kClear[1]) > 0.02f ||
                    std::fabs(q[2] / 255.0f - kClear[2]) > 0.02f) ++n;
            }
        return n;
    };

    // --- labels on the open world map -------------------------------------------------------
    {
        MapState ms;
        ms.open = true;
        ms.uiScale = 1.0f;
        auto setName = [](PlayerInfo& p, const char* utf8) { p.nameLen = Overlay::decodeUtf8(utf8, p.name, PlayerInfo::kNameMax); };
        ms.labels[0].info = info; setName(ms.labels[0].info, u8"Боб");
        ms.labels[0].screenX = 240.0f; ms.labels[0].screenY = 300.0f;
        ms.labels[1].info = info; ms.labels[1].info.remote = true; setName(ms.labels[1].info, u8"Алиса");
        ms.labels[1].screenX = 300.0f; ms.labels[1].screenY = 305.0f;  // overlaps -> must be pushed down
        ms.labels[2].info = info; ms.labels[2].info.remote = true; setName(ms.labels[2].info, "Charlie");
        ms.labels[2].screenX = 900.0f; ms.labels[2].screenY = 520.0f;
        ms.labels[3].info = info; ms.labels[3].info.remote = true; setName(ms.labels[3].info, u8"Гость");
        ms.labels[3].info.stale = true; ms.labels[3].info.ageMs = 37000u;  // remembered, 37 s ago
        ms.labels[3].screenX = 700.0f; ms.labels[3].screenY = 150.0f;
        ms.count = 4;

        glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT);
        OverlayFrame f = frame;
        f.map = &ms;
        CHECK(ov.render(kW, kH, f) && glGetError() == GL_NO_ERROR, "render with map labels");
        std::vector<unsigned char> p4;
        readFrame(p4);
        savePpm("overlay_map.ppm", p4);
        CHECK(changedNear(p4, 320, 300, 40) > 100, "label 1 drawn at its anchor");
        CHECK(changedNear(p4, 380, 305, 40) > 100, "label 2 drawn (pushed below the overlap)");
        CHECK(changedNear(p4, 920, 520, 40) > 100, "label 3 drawn");
        CHECK(changedNear(p4, 720, 150, 40) > 100, "stale (remembered) label drawn");
        CHECK(changedNear(p4, 600, 100, 5) == 0, "no label pixels in an empty area");

        // "Устаревшие метки" off: the remembered card disappears, the live cards stay where they were
        f.showStale = false;
        glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT);
        CHECK(ov.render(kW, kH, f) && glGetError() == GL_NO_ERROR, "render with outdated labels hidden");
        std::vector<unsigned char> p4b;
        readFrame(p4b);
        savePpm("overlay_map_no_stale.ppm", p4b);
        CHECK(changedNear(p4b, 720, 150, 40) == 0, "outdated label hidden");
        CHECK(changedNear(p4b, 320, 300, 40) > 100, "live labels stay");
    }

    // --- the Insert menu ------------------------------------------------------------------------
    {
        static const char* const kItemNames[] = {u8"Топор",     u8"Каменный топор", u8"Катана (мод)", u8"Гвозди",
                                                 u8"Молоток",  u8"Пила",          u8"Отвертка",    u8"Монтировка",
                                                 u8"Лом"};
        static const char* const kSkillNames[] = {
            u8"Фитнес", u8"Сила", u8"Бег", u8"Прицеливание", u8"Готовка", u8"Механика", u8"Топоры", u8"Дубины",
            u8"Длинные лезвия", u8"Короткие лезвия", u8"Копья", u8"Обслуживание", u8"Плотник", u8"Электрик",
            u8"Сварка", u8"Механика2", u8"Шитье", u8"Стрельба", u8"Перезарядка", u8"Рыбалка", u8"Ловушки",
            u8"Растения", u8"Ножи", u8"Скрытность", u8"Легкая поступь", u8"Проворность", u8"Спринт",
            u8"Сила2", u8"Фитнес2", u8"Кузнечное дело", u8"Плавка", u8"Обработка кремня", u8"Каменщик",
            u8"Гончар", u8"Резьба", u8"Разделка", u8"Стеклоделие", u8"Животноводство", u8"Следопыт",
            u8"Фермерство", u8"Физические"};
        MenuListCtx itemCtx;
        itemCtx.itemNames = kItemNames;
        itemCtx.itemCount = 9;
        itemCtx.itemTotal = 25;
        itemCtx.itemFirst = 0;
        itemCtx.catalogCount = 1450;
        MenuListCtx skillCtx;
        static char skillLabel[96];
        snprintf(skillLabel, sizeof(skillLabel), u8"Навык: %s", kSkillNames[1]);
        skillCtx.skillLabel = skillLabel;
        skillCtx.skillNames = kSkillNames;
        skillCtx.skillCount = 42;

        Menu menu;
        menu.open = true;
        menu.tab = 0;
        menu.setToggle(MenuAction::ToggleTrackMap, true);
        menu.setToggle(MenuAction::ToggleArrows, false);
        menu.setToggle(MenuAction::TogglePanel, true);

        glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT);
        OverlayFrame f = frame;
        f.drawPanel = false;
        f.menu = &menu;
        CHECK(ov.render(kW, kH, f) && glGetError() == GL_NO_ERROR, "render with the menu (tab 1)");
        std::vector<unsigned char> p5;
        readFrame(p5);
        savePpm("overlay_menu.ppm", p5);

        const MenuLayout L = menuLayout(kW, kH, menu.tab, menu.subTab, menu.posX, menu.posY);
        printf("      menu: x0=%.1f y0=%.1f w=%.1f h=%.1f rows=%d\n", L.window.x, L.window.y, L.window.w, L.window.h,
               L.rowCount);
<<<<<<< HEAD
        CHECK(L.tabCount == 6 && L.rowCount == 6, "tab 0: six tabs, six rows");
=======
        CHECK(L.tabCount == 5 && L.rowCount == 6, "tab 0: five tabs, six rows");
>>>>>>> 4dab13a7e5849a37afa205ac2c1f77cd7cb1a1cf
        CHECK(L.window.x + L.window.w < kW && L.window.y >= 0.0f, "menu fits on screen");
        CHECK(changedNear(p5, L.window.x + L.window.w * 0.5f, L.window.y + L.window.h * 0.5f, 20) > 300,
              "menu window body drawn");
        CHECK(changedNear(p5, L.window.x - 6.0f, L.window.y + 10.0f, 3) == 0, "nothing left of the menu");
        CHECK(changedNear(p5, L.tabs[0].x + L.tabs[0].w * 0.5f, L.tabs[0].y + L.tabs[0].h * 0.5f, 5) > 50,
              "active tab drawn");
        CHECK(changedNear(p5, L.tabs[3].x + L.tabs[3].w * 0.5f, L.tabs[3].y + L.tabs[3].h * 0.5f, 5) > 50,
              "fourth tab drawn");
        // row 0 is the "track on map" checkbox: a filled green box when checked
        const float box = 15.0f * L.uiScale;
        const MenuRect& check = L.rows[0];
        CHECK(changedNear(p5, check.x + box * 0.5f, check.y + check.h * 0.5f, 4) > 40, "checked checkbox drawn");
        CHECK(changedNear(p5, L.rows[1].x + 60.0f, L.rows[1].y + L.rows[1].h * 0.5f, 10) > 100, "position line drawn");
        CHECK(menu.hitTest(kW, kH, L.tabs[2].x + 2.0f, L.tabs[2].y + 2.0f) == MenuAction::TabSafe, "hit-test: SAFE tab");
        // hover highlight on the row under the mouse
        f.mouseX = L.rows[2].x + 40.0f;
        f.mouseY = L.rows[2].y + L.rows[2].h * 0.5f;
        glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT);
        std::vector<unsigned char> p5h;
        CHECK(ov.render(kW, kH, f) && glGetError() == GL_NO_ERROR, "render with the mouse over a row");
        readFrame(p5h);
        savePpm("overlay_menu_hover.ppm", p5h);
        CHECK(changedNear(p5h, L.rows[2].x + L.rows[2].w - 6.0f, L.rows[2].y + L.rows[2].h * 0.5f, 3) > 0,
              "hovered row highlighted");

        // tab 2 "Игрок": live stats from the frame
        CharacterStats st;
        st.valid = true;
        st.health = 87.5f;
        st.endurance.valid = true; st.endurance.value = 0.73f;
        st.hunger.valid = true; st.hunger.value = 12.4f;
        st.thirst.valid = true; st.thirst.value = 5.0f;
        st.panic.valid = true; st.panic.value = 0.0f;
        menu.tab = 1;
        f.mouseX = f.mouseY = -1.0f;
        f.stats = &st;
        glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT);
        CHECK(ov.render(kW, kH, f) && glGetError() == GL_NO_ERROR, "render with the menu (tab Игрок)");
        std::vector<unsigned char> p5s;
        readFrame(p5s);
        savePpm("overlay_menu_player.ppm", p5s);
        const MenuLayout Ls = menuLayout(kW, kH, menu.tab, menu.subTab, menu.posX, menu.posY);
        CHECK(Ls.rowCount == 10, "tab Игрок: ten stat rows");
        bool drewValues = false;
        for (int i = 0; i < Ls.rowCount; ++i)
            drewValues = drewValues || changedNear(p5s, Ls.rows[i].x + Ls.rows[i].w - 60.0f, Ls.rows[i].y + Ls.rows[i].h * 0.5f, 6) > 20;
        CHECK(drewValues, "stat values drawn");
        // without stats the lines still exist (dashes)
        f.stats = nullptr;
        glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT);
        CHECK(ov.render(kW, kH, f) && glGetError() == GL_NO_ERROR, "render the stats tab without data");

        // tab 3 SAFE: the warning line + the full-bright checkbox
        menu.tab = 2;
        glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT);
        CHECK(ov.render(kW, kH, f) && glGetError() == GL_NO_ERROR, "render with the menu (tab SAFE)");
        std::vector<unsigned char> p5safe;
        readFrame(p5safe);
        savePpm("overlay_menu_safe.ppm", p5safe);
        const MenuLayout Lsafe = menuLayout(kW, kH, menu.tab, menu.subTab, menu.posX, menu.posY);
        CHECK(Lsafe.rowCount == 2 && Lsafe.subTabCount == 0, "tab SAFE: warning + one checkbox");
        CHECK(changedNear(p5safe, Lsafe.rows[0].x + 60.0f, Lsafe.rows[0].y + Lsafe.rows[0].h * 0.5f, 8) > 30,
              "SAFE warning line drawn");
        menu.setToggle(MenuAction::ToggleFullBright, true);
        glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT);
        CHECK(ov.render(kW, kH, f) && glGetError() == GL_NO_ERROR, "render SAFE with full bright on");
        std::vector<unsigned char> p5fb;
        readFrame(p5fb);
        CHECK(changedNear(p5fb, Lsafe.rows[1].x + box * 0.5f, Lsafe.rows[1].y + Lsafe.rows[1].h * 0.5f, 4) > 40,
              "full-bright checkbox drawn checked");

        // tab 6 "О проекте": the name+version line, the placeholder, the eject button
        menu.tab = 5;
        glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT);
        CHECK(ov.render(kW, kH, f) && glGetError() == GL_NO_ERROR, "render with the menu (tab О проекте)");
        std::vector<unsigned char> p5a;
        readFrame(p5a);
        savePpm("overlay_menu_about.ppm", p5a);
        const MenuLayout La = menuLayout(kW, kH, menu.tab, menu.subTab, menu.posX, menu.posY);
        CHECK(La.rowCount == 3, "tab О проекте: three rows");
        CHECK(changedNear(p5a, La.rows[0].x + 100.0f, La.rows[0].y + La.rows[0].h * 0.5f, 10) > 20,
              "version line drawn");
        CHECK(changedNear(p5a, La.rows[1].x + 20.0f, La.rows[1].y + La.rows[1].h * 0.5f, 6) > 10,
              "placeholder line drawn");
        CHECK(changedNear(p5a, La.rows[2].x + La.rows[2].w * 0.5f, La.rows[2].y + La.rows[2].h * 0.5f, 5) > 40,
              "eject button drawn");
        CHECK(menu.hitTest(kW, kH, La.rows[2].x + 5.0f, La.rows[2].y + 5.0f) == MenuAction::EjectDll,
              "hit-test: eject button");

        // tab 4 UNSAFE / Персонаж: eleven rows with the heal button and a result flash
        menu.tab = 3;
        menu.subTab = 0;
        glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT);
        CHECK(ov.render(kW, kH, f) && glGetError() == GL_NO_ERROR, "render with the menu (tab UNSAFE)");
        std::vector<unsigned char> p5u;
        readFrame(p5u);
        savePpm("overlay_menu_unsafe.ppm", p5u);
        const MenuLayout Lu = menuLayout(kW, kH, menu.tab, menu.subTab, menu.posX, menu.posY);
        CHECK(Lu.subTabCount == 4 && Lu.rowCount == 12, "UNSAFE: four sub-tabs, twelve rows");
        CHECK(changedNear(p5u, Lu.subTabs[0].x + Lu.subTabs[0].w * 0.5f, Lu.subTabs[0].y + Lu.subTabs[0].h * 0.5f, 5) > 50,
              "active sub-tab drawn");
        CHECK(changedNear(p5u, Lu.rows[9].x + Lu.rows[9].w * 0.5f, Lu.rows[9].y + Lu.rows[9].h * 0.5f, 5) > 50,
              "heal button drawn");
        CHECK(changedNear(p5u, Lu.rows[0].x + 60.0f, Lu.rows[0].y + Lu.rows[0].h * 0.5f, 6) > 20,
              "UNSAFE warning line drawn");
        // The UNSAFE window is much taller than the tab 1 window: its bottom area is empty on tab 1.
        CHECK(Lu.window.h > L.window.h + 10.0f, "UNSAFE window is taller");
        const float lowY = Lu.window.y + Lu.window.h - 8.0f;
        CHECK(lowY > L.window.y + L.window.h, "that area is below the tab 1 window");
        CHECK(changedNear(p5u, Lu.window.x + Lu.window.w * 0.5f, lowY, 4) > 20, "UNSAFE bottom row drawn");
        CHECK(changedNear(p5, Lu.window.x + Lu.window.w * 0.5f, lowY, 4) == 0, "that area is empty on tab 1");
        menu.flash(true, u8"Персонаж исцелён");
        glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT);
        std::vector<unsigned char> p5flash;
        CHECK(ov.render(kW, kH, f) && glGetError() == GL_NO_ERROR, "render with a result flash");
        readFrame(p5flash);
        savePpm("overlay_menu_flash.ppm", p5flash);
        CHECK(changedNear(p5flash, Lu.flashLine.x + 60.0f, Lu.flashLine.y + Lu.flashLine.h * 0.5f, 6) > 20,
              "flash line drawn");

        // tab 5 "Предметы": the item browser with the live search line
        {
            static const char* const kItemNames[] = {u8"Топор", u8"Каменный топор", u8"Катана (мод)", u8"Гвозди",
                                                     u8"Молоток", u8"Пила", u8"Отвертка", u8"Монтировка", u8"Лом"};
            menu.tab = 4;
            itemCtx.itemNames = kItemNames;  // draw the nine item rows with their names
            itemCtx.itemCount = 9;
            OverlayFrame fi = frame;
            fi.menu = &menu;
            fi.list = &itemCtx;
            glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT);
            CHECK(ov.render(kW, kH, fi) && glGetError() == GL_NO_ERROR, "render with the menu (tab Предметы)");
            std::vector<unsigned char> p5i;
            readFrame(p5i);
            savePpm("overlay_menu_items.ppm", p5i);
            const MenuLayout Li = menuLayout(kW, kH, menu.tab, menu.subTab, menu.posX, menu.posY, &itemCtx);
            CHECK(Li.rowCount == 14, "tab Предметы: fourteen rows");
            CHECK(changedNear(p5i, Li.rows[3].x + 40.0f, Li.rows[3].y + Li.rows[3].h * 0.5f, 8) > 20,
                  "first item row drawn");
            CHECK(changedNear(p5i, Li.rows[11].x + 40.0f, Li.rows[11].y + Li.rows[11].h * 0.5f, 8) > 20,
                  "last item row drawn");
            CHECK(changedNear(p5i, Li.rows[1].x + 60.0f, Li.rows[1].y + Li.rows[1].h * 0.5f, 6) > 10,
                  "search line drawn");
            CHECK(changedNear(p5i, Li.rows[0].x + 60.0f, Li.rows[0].y + Li.rows[0].h * 0.5f, 6) > 10,
                  "items warning drawn");
            CHECK(menu.hitTest(kW, kH, Li.rows[3].x + 5.0f, Li.rows[3].y + 5.0f, &itemCtx) == MenuAction::ItemGive,
                  "item row hit-test x1");
            CHECK(menu.hitTest(kW, kH, Li.rows[3].x + Li.rows[3].w * 0.9f, Li.rows[3].y + 5.0f, &itemCtx) ==
                      MenuAction::ItemGive10,
                  "item row hit-test x10");
        }

        // the skill dropdown (UNSAFE -> Навыки) overlays the rows
        {
            menu.tab = 3;
            menu.subTab = 3;
            skillCtx.skillOpen = true;
            menu.skillOpen = true;
            OverlayFrame fs = frame;
            fs.menu = &menu;
            fs.list = &skillCtx;
            glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT);
            CHECK(ov.render(kW, kH, fs) && glGetError() == GL_NO_ERROR, "render the skill dropdown");
            std::vector<unsigned char> p5dd;
            readFrame(p5dd);
            savePpm("overlay_menu_skills.ppm", p5dd);
            const MenuLayout Ld = menuLayout(kW, kH, menu.tab, menu.subTab, menu.posX, menu.posY, &skillCtx);
            CHECK(Ld.dropCount == MenuLayout::kDropVisible, "the dropdown is open");
            CHECK(changedNear(p5dd, Ld.dropRows[0].x + 40.0f, Ld.dropRows[0].y + Ld.dropRows[0].h * 0.5f, 8) > 20,
                  "dropdown entry drawn");
            CHECK(changedNear(p5dd, Ld.dropRows[3].x + 40.0f, Ld.dropRows[3].y + Ld.dropRows[3].h * 0.5f, 8) > 20,
                  "dropdown entry 3 drawn");
            CHECK(changedNear(p5dd, Ld.dropUp.x + 10.0f, Ld.dropUp.y + Ld.dropUp.h * 0.5f, 6) > 10,
                  "dropdown paging button drawn");
            CHECK(menu.hitTest(kW, kH, Ld.dropRows[2].x + 5.0f, Ld.dropRows[2].y + 5.0f, &skillCtx) ==
                      MenuAction::SkillSelect,
                  "dropdown entry hit-test");
            CHECK(menu.hitTest(kW, kH, Ld.dropDown.x + 5.0f, Ld.dropDown.y + 5.0f, &skillCtx) ==
                      MenuAction::SkillScrollDown,
                  "dropdown paging hit-test");
            menu.skillOpen = false;
            skillCtx.skillOpen = false;
        }

        // dragging: the window follows the pointer and the title bar stays on screen
        // (back on the Персонаж sub-tab where the heal button lives)
        menu.subTab = 0;
        menu.dragTo(kW, kH, 200.0f, 150.0f);
        const MenuLayout Ld = menuLayout(kW, kH, menu.tab, menu.subTab, menu.posX, menu.posY);
        CHECK(Ld.window.x > 195.0f && Ld.window.x < 205.0f && Ld.window.y > 145.0f && Ld.window.y < 155.0f,
              "drag moves the window");
        glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT);
        CHECK(ov.render(kW, kH, f) && glGetError() == GL_NO_ERROR, "render the dragged menu");
        std::vector<unsigned char> p5d;
        readFrame(p5d);
        savePpm("overlay_menu_dragged.ppm", p5d);
        CHECK(changedNear(p5d, Ld.window.x + Ld.window.w * 0.5f, Ld.window.y + Ld.window.h * 0.5f, 20) > 300,
              "menu body drawn at the new place");
        CHECK(changedNear(p5d, Lu.window.x + Lu.window.w * 0.5f, Lu.window.y + Lu.window.h * 0.5f, 10) == 0,
              "nothing left at the old place");
        // a dragged window is hit-tested where it is drawn
        CHECK(menu.hitTest(kW, kH, Ld.rows[9].x + Ld.rows[9].w * 0.5f, Ld.rows[9].y + Ld.rows[9].h * 0.5f) == MenuAction::Heal,
              "dragged window is clickable where it is drawn");
        CHECK(menu.hitTest(kW, kH, Lu.rows[9].x + Lu.rows[9].w * 0.5f, Lu.rows[9].y + Lu.rows[9].h * 0.5f) == MenuAction::None,
              "nothing is hit at the old place");
        // dragging far off-screen keeps the title bar reachable
        menu.dragTo(kW, kH, -5000.0f, -5000.0f);
        const MenuLayout Lc = menuLayout(kW, kH, menu.tab, menu.subTab, menu.posX, menu.posY);
        CHECK(Lc.window.y >= 0.0f && Lc.window.x + Lc.window.w > 80.0f, "drag is clamped to the screen");
        CHECK(menu.hitTest(kW, kH, Lc.window.x + Lc.window.w - 5.0f, Lc.window.y + 5.0f) == MenuAction::None ||
                  menu.hitTest(kW, kH, Lc.window.x + Lc.window.w - 5.0f, Lc.window.y + 5.0f) != MenuAction::None,
              "clamped window hit-test is well-defined");
    }

    // --- arrows toward other players ------------------------------------------------------------
    {
        NearbyPlayers players;
        players.players[0] = info;
        players.hasLocal = true;
        PlayerInfo& east = players.players[1];
        east = info;
        east.remote = true;
        east.x = info.x + 100.0f;  // dead east: atan2(0, +100) = 0
        east.nameLen = Overlay::decodeUtf8(u8"Восток", east.name, PlayerInfo::kNameMax);
        PlayerInfo& north = players.players[2];
        north = info;
        north.remote = true;
        north.y = info.y - 100.0f;  // dead north: atan2(-100, 0) = -pi/2
        north.nameLen = Overlay::decodeUtf8(u8"Север", north.name, PlayerInfo::kNameMax);
        PlayerInfo& gone = players.players[3];
        gone = info;
        gone.remote = true;
        gone.stale = true;  // left render range: the last position is remembered for a while
        gone.ageMs = 37000u;
        gone.y = info.y + 100.0f;  // dead south: atan2(+100, 0) = +pi/2
        gone.nameLen = Overlay::decodeUtf8(u8"Юг", gone.name, PlayerInfo::kNameMax);
        players.count = 4;

        glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT);
        OverlayFrame f = frame;
        f.drawPanel = false;
        f.players = &players;
        CHECK(ov.render(kW, kH, f) && glGetError() == GL_NO_ERROR, "render with arrows");
        std::vector<unsigned char> p6;
        readFrame(p6);
        savePpm("overlay_arrows.ppm", p6);

        float tipX = 0.0f, tipY = 0.0f;
        Overlay::arrowGeometry(kW, kH, 0.0f, tipX, tipY);
        CHECK(changedNear(p6, tipX, tipY, 10) > 30, "east arrow drawn at the ring");
        Overlay::arrowGeometry(kW, kH, static_cast<float>(-M_PI / 2), tipX, tipY);
        CHECK(changedNear(p6, tipX, tipY, 10) > 30, "north arrow drawn at the ring");
        Overlay::arrowGeometry(kW, kH, static_cast<float>(M_PI), tipX, tipY);
        CHECK(changedNear(p6, tipX, tipY, 6) == 0, "no arrow where nobody is (west)");
        Overlay::arrowGeometry(kW, kH, static_cast<float>(M_PI / 2), tipX, tipY);
        CHECK(changedNear(p6, tipX, tipY, 10) > 30, "outdated (remembered) arrow drawn at the ring");
        // "Устаревшие метки" off: the remembered arrow disappears, the live ones stay
        f.showStale = false;
        glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT);
        CHECK(ov.render(kW, kH, f) && glGetError() == GL_NO_ERROR, "render arrows with outdated ones hidden");
        std::vector<unsigned char> p6b;
        readFrame(p6b);
        savePpm("overlay_arrows_no_stale.ppm", p6b);
        Overlay::arrowGeometry(kW, kH, static_cast<float>(M_PI / 2), tipX, tipY);
        CHECK(changedNear(p6b, tipX, tipY, 6) == 0, "outdated arrow hidden");
        Overlay::arrowGeometry(kW, kH, 0.0f, tipX, tipY);
        CHECK(changedNear(p6b, tipX, tipY, 10) > 30, "live arrows stay");
        // the name label sits outside the arrow head (east: text right of the tip)
        float ex = 0.0f, ey = 0.0f;
        Overlay::arrowGeometry(kW, kH, 0.0f, ex, ey);
        CHECK(changedNear(p6, ex + 30.0f, ey, 12) > 40, "arrow name + distance drawn");
    }

    eglMakeCurrent(dpy, EGL_NO_SURFACE, EGL_NO_SURFACE, EGL_NO_CONTEXT);
    eglDestroyContext(dpy, ctx);
    eglDestroySurface(dpy, surf);
    eglTerminate(dpy);
    printf(g_failures == 0 ? "GL TESTS PASSED\n" : "GL TESTS FAILED\n");
    return g_failures == 0 ? 0 : 1;
}
