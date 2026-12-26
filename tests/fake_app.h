// The engine's side of the pretend App: a program that wants a picture on show puts one here. Without onSize there is none.
#pragma once
#include <windows.h>
#include <functional>
#include <vector>
#include "engine/drawing.h"

struct IDXGISwapChain;

namespace atom {

struct FakeEngine {
    std::function<IDXGISwapChain*(SIZE)> onSize;        // draws the picture in this size. Null: the engine draws in its own window from now on
    std::function<void()> onEnd;                        // App::shutdown, before anything else
    bool step = false;                                  // it takes the sizes one by one, whenever App::onPlayerMessage is called, as the real one does with each frame
    std::vector<SIZE> steps;
    // What the main window has asked for.
    Drawing drawing = Drawing::Window;
    SIZE asked{};
    int screenChanges = 0;
    // What it is told.
    IDXGISwapChain* chain = nullptr;
    SIZE size{};
};
inline FakeEngine fakeEngine;

}  // namespace atom
