// Общее для трёх файлов реализации Overlay: палитра цветов и помощники текста.
// Не является частью открытого интерфейса оверлея.
#pragma once
#include <cstdint>

#include "render/gl_platform.h"

namespace ovl {

// Функции GL 1.2/1.3/2.0, найденные один раз в Overlay::loadProcs (nullptr, если их нет).
extern void(APIENTRY* pGlActiveTexture)(GLenum texture);
extern void(APIENTRY* pGlUseProgram)(GLuint program);
extern void(APIENTRY* pGlBlendEquation)(GLenum mode);

// Палитра (каждый цвет — RGBA, компоненты 0..1). Значения — в overlay_widgets.cpp.
extern const float kColorBorder[4];
extern const float kColorBg[4];
extern const float kColorTitleBg[4];
extern const float kColorTitle[4];
extern const float kColorName[4];
extern const float kColorCoords[4];
extern const float kColorSquare[4];
extern const float kColorStatus[4];
extern const float kColorError[4];
extern const float kColorLocalName[4];
extern const float kColorHint[4];
extern const float kColorMenuBorder[4];
extern const float kColorMenuBg[4];
extern const float kColorMenuTitleBg[4];
extern const float kColorTabActive[4];
extern const float kColorTabIdle[4];
extern const float kColorCheckOff[4];
extern const float kColorCheckOn[4];
extern const float kColorRowHover[4];
extern const float kColorButton[4];
extern const float kColorFlashOk[4];
extern const float kColorFlashErr[4];
extern const float kColorArrow[4];
extern const float kColorArrowText[4];
extern const float kColorStaleName[4];
extern const float kColorSafe[4];
extern const float kColorStaleArrow[4];

// Дописывает UTF-8-текст к буферу кодовых символов (UTF-32); возвращает новую длину.
int appendUtf8(uint32_t* dst, int dstLen, int cap, const char* utf8);
// «37с» / «4м» для запомненной («устаревшей») позиции.
int appendAge(uint32_t* dst, int dstLen, int cap, unsigned ageMs);
inline float clampf(float v, float lo, float hi) { return v < lo ? lo : (v > hi ? hi : v); }

}  // namespace ovl
