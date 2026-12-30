// Keyboard and mouse for the overlay. The overlay never swallows input: every key and
// click still reaches the game. This module only OBSERVES the input - edge-detected key
// presses, the cursor in window client pixels, typed characters for the item search.
#pragma once
#include <windows.h>

class Menu;

// One frame of input, sampled by poll().
struct InputState {
    bool gameFocused = false;   // the game window is the foreground window
    HWND window = nullptr;      // the game window (from the swap DC)
    bool hasGlContext = false;  // SwapBuffers on a real GL context
    bool insertPressed = false; // edge: Insert toggles the menu
    bool f9Pressed = false;     // edge: F9 writes the UI tree report
    bool lmbDown = false;       // level: left mouse button
    bool lmbPressed = false;    // edge
    float mouseX = -1.0f;       // cursor in window CLIENT pixels (-1: unknown)
    float mouseY = -1.0f;
    int clientW = 0;            // the window's client size
    int clientH = 0;
};

// Samples the input once per frame. `hdc` is the DC of the frame being swapped.
InputState pollInput(HDC hdc);

// Types the printable keys pressed - or held, with text-field auto-repeat - into the
// item search buffer (active keyboard layout, Russian included; VK_BACK removes a whole
// character).
void typeMenuSearch(Menu& menu);

// The keys that can end up in the search buffer.
bool isSearchKey(int vk);
