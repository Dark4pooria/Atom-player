// What one window shows, as a DirectComposition tree. Back to front: ground - picture - base (the window's own pixels) - for every
// layer its glass, then its pixels. A popup on glass has: glass - base. Nothing here commits; see commitComposition().
#pragma once
#include "ui/surface.h"

namespace ui {

// Something that lies behind a glass, in px of the window it belongs to.
struct Sheet {
    // Scaled, then moved. The rest is the part of the window it is cut to, w = 0: not cut.
    struct Place { float x = 0, y = 0, sx = 1, sy = 1, left = 0, top = 0, w = 0, h = 0; bool operator==(const Place&) const = default; };
    ComPtr<IUnknown> pixels;
    Place place;
    ComPtr<IDCompositionEffect> effect;           // the fade of its layer
    bool operator==(const Sheet&) const = default;
};

class Fade {
public:
    float now() const;
    bool to(IDCompositionVisual2*, float opacity, int ms);   // from where it is now; false when nothing changes
    IDCompositionEffect* effect() const { return effect_.Get(); }
private:
    ComPtr<IDCompositionEffectGroup> effect_;
    float from_ = 1, to_ = 1;
    ULONGLONG start_ = 0;
    int ms_ = 0;
};

// A rounded piece of glass: the sheets once more, blurred and cut to the box.
class Backdrop {
public:
    struct Shape {
        RECT box{};                               // in px of the window that has the glass
        float scale = 1;
        SIZE behind{};                            // the window behind it
        POINT at{};                               // where that window's client area begins
        bool beside = false;                      // the box may lie beside that window, and is solid there
        bool same(const Shape&) const;
    };
    bool set(const Shape&, std::vector<Sheet>);   // true when something changed
    bool clear();                                 // lets go of the sheets
    IDCompositionVisual2* visual() const { return clip_.Get(); }
private:
    bool create();
    Shape shape_;
    std::vector<Sheet> sheets_;
    ComPtr<IDCompositionVisual2> clip_, ground_, blurred_, cut_, moved_;
    ComPtr<IDCompositionGaussianBlurEffect> blur_;
    ComPtr<IDCompositionRectangleClip> round_;
};

class Stage {
public:
    struct Part { const void* layer = nullptr; RECT box{}; POINT at{}; IDXGISwapChain1* pixels = nullptr; };   // `at`: upper left of the pixels
    struct Scene {
        SIZE client{};
        float scale = 1;
        bool ground = false, blur = false;
        IDXGISwapChain1* base = nullptr;          // null: not in the tree
        std::vector<Part> layers;
        const Stage* behind = nullptr;            // a popup on glass: the main window, and where its client area begins
        POINT behindAt{};
        RECT box{};
    };
    void attach(HWND hwnd, bool overChildren) { hwnd_ = hwnd; overChildren_ = overChildren; }
    // All of these: true when something changed, and then somebody has to commit it.
    bool show(const Scene&);
    bool setPicture(IDXGISwapChain*, RECT px, const Fit&);
    bool hasPicture() const { return picture_ != nullptr; }
    bool fade(float opacity, int ms);
    bool fadeLayer(const void* layer, float opacity, int ms);    // of a layer that is in the scene
    void release();

private:
    struct Node {
        const void* layer = nullptr;
        size_t position = 0;                      // in the latest scene
        bool shown = false, built = false, onGlass = false;
        RECT box{};
        POINT at{};
        ComPtr<IDXGISwapChain1> pixels;
        ComPtr<IDCompositionVisual2> root, above;
        Backdrop glass;
        Fade fade;
    };
    bool ensureTarget();
    void placePicture();
    Node* node(const void* layer, bool create);
    bool showLayer(Node&, const Part&, const Scene&);
    std::vector<Sheet> sheets(bool withLayers) const;

    HWND hwnd_ = nullptr;
    bool overChildren_ = false;
    ComPtr<IDCompositionTarget> target_;
    ComPtr<IDCompositionVisual2> root_, groundVisual_, pictureVisual_, baseVisual_;
    ComPtr<IDXGISwapChain> picture_;
    Sheet::Place picturePlace_;
    ComPtr<IDXGISwapChain1> ground_, base_;
    SIZE client_{};
    Backdrop glass_;                              // of a popup
    std::vector<std::unique_ptr<Node>> nodes_;    // back to front
    std::vector<IDCompositionVisual2*> order_;    // the root's children, back to front
    Fade fade_;
};

}  // namespace ui
