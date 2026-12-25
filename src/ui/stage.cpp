#include "ui/stage.h"
#include <algorithm>
#include <cmath>

namespace ui {
namespace {

ComPtr<IDCompositionVisual2> newVisual() {
    ComPtr<IDCompositionVisual2> visual;
    if (composition()) composition()->CreateVisual(&visual);
    return visual;
}

void append(IDCompositionVisual2* parent, IDCompositionVisual2* child) {
    parent->AddVisual(child, FALSE, nullptr);     // "not above nothing" is in front of all others
}

void place(IDCompositionVisual2* visual, const Sheet::Place& at) {
    visual->SetTransform(D2D1::Matrix3x2F(at.sx, 0, 0, at.sy, at.x, at.y));
    if (at.w > 0) visual->SetClip(D2D1::RectF(0, 0, at.w / at.sx, at.h / at.sy));      // the clip is scaled with the visual
}

bool replace(IDCompositionVisual2* visual, ComPtr<IDXGISwapChain1>& now, IDXGISwapChain1* wanted) {
    if (now.Get() == wanted) return false;
    now = wanted;
    visual->SetContent(wanted);
    return true;
}

D2D1_RECT_F toF(const RECT& r) { return D2D1::RectF(static_cast<float>(r.left), static_cast<float>(r.top), static_cast<float>(r.right), static_cast<float>(r.bottom)); }
Sheet::Place cover(const RECT& r) { return {static_cast<float>(r.left), static_cast<float>(r.top), static_cast<float>(r.right - r.left), static_cast<float>(r.bottom - r.top)}; }

}  // namespace

// ---- fading ----------------------------------------------------------------------------------------------------

float Fade::now() const {
    const ULONGLONG passed = GetTickCount64() - start_;
    if (ms_ <= 0 || passed >= static_cast<ULONGLONG>(ms_)) return to_;
    const float t = static_cast<float>(passed) / ms_;
    return from_ + (to_ - from_) * t * (2 - t);
}

bool Fade::to(IDCompositionVisual2* visual, float opacity, int ms) {
    const float from = now();
    if (from == opacity && to_ == opacity) return false;
    ComPtr<IDCompositionEffectGroup> effect;
    if (FAILED(composition()->CreateEffectGroup(&effect))) return false;
    from_ = from;
    to_ = opacity;
    start_ = GetTickCount64();
    ms_ = from == opacity ? 0 : ms;
    ComPtr<IDCompositionAnimation> animation;
    if (ms_ > 0 && SUCCEEDED(composition()->CreateAnimation(&animation))) {
        const double seconds = ms / 1000.0;
        const float change = opacity - from;                   // ease out: from + change * (2t - t^2)
        animation->AddCubic(0, from, static_cast<float>(2 * change / seconds), static_cast<float>(-change / (seconds * seconds)), 0);
        animation->End(seconds, opacity);
        effect->SetOpacity(animation.Get());
    } else {
        effect->SetOpacity(opacity);
    }
    effect_ = ms_ <= 0 && opacity >= 1 ? nullptr : std::move(effect);
    visual->SetEffect(effect_.Get());
    return true;
}

// ---- a piece of glass ------------------------------------------------------------------------------------------

bool Backdrop::Shape::same(const Shape& o) const {
    return EqualRect(&box, &o.box) && scale == o.scale && behind.cx == o.behind.cx && behind.cy == o.behind.cy && at.x == o.at.x && at.y == o.at.y && beside == o.beside;
}

bool Backdrop::create() {
    if (clip_) return true;
    ComPtr<IDCompositionVisual2> clip = newVisual();
    ground_ = newVisual();
    blurred_ = newVisual();
    cut_ = newVisual();
    moved_ = newVisual();
    blur_ = gaussianBlur();
    if (!clip || !ground_ || !blurred_ || !cut_ || !moved_ || !blur_ || FAILED(composition()->CreateRectangleClip(&round_))) return false;
    blur_->SetInput(0, nullptr, 0);
    blurred_->SetEffect(blur_.Get());
    clip->SetClip(round_.Get());
    clip->SetBorderMode(DCOMPOSITION_BORDER_MODE_SOFT);        // smooth corners
    append(clip.Get(), ground_.Get());
    append(clip.Get(), blurred_.Get());
    append(blurred_.Get(), cut_.Get());
    append(cut_.Get(), moved_.Get());
    clip_ = std::move(clip);
    return true;
}

bool Backdrop::set(const Shape& shape, std::vector<Sheet> sheets) {
    const bool reshape = !clip_ || !shape.same(shape_), refill = !clip_ || sheets != sheets_;
    if ((!reshape && !refill) || !create()) return false;
    if (reshape) {
        shape_ = shape;
        const D2D1_RECT_F box = toF(shape.box);
        const float r = glass::radius * shape.scale, sigma = glass::blur * shape.scale, reach = std::ceil(3 * sigma);
        round_->SetLeft(box.left);
        round_->SetTop(box.top);
        round_->SetRight(box.right);
        round_->SetBottom(box.bottom);
        using Set = HRESULT (__stdcall IDCompositionRectangleClip::*)(float);
        for (const Set corner : std::initializer_list<Set>{&IDCompositionRectangleClip::SetTopLeftRadiusX, &IDCompositionRectangleClip::SetTopLeftRadiusY,
                                 &IDCompositionRectangleClip::SetTopRightRadiusX, &IDCompositionRectangleClip::SetTopRightRadiusY,
                                 &IDCompositionRectangleClip::SetBottomLeftRadiusX, &IDCompositionRectangleClip::SetBottomLeftRadiusY,
                                 &IDCompositionRectangleClip::SetBottomRightRadiusX, &IDCompositionRectangleClip::SetBottomRightRadiusY})
            (round_.Get()->*corner)(r);
        blur_->SetStandardDeviation(sigma);
        // Near the edge of its own window a bar must not get dark: the last line of the picture goes on there.
        blur_->SetBorderMode(shape.beside ? D2D1_BORDER_MODE_SOFT : D2D1_BORDER_MODE_HARD);
        place(ground_.Get(), cover(shape.box));
        cut_->SetClip(D2D1::RectF(box.left - reach, box.top - reach, box.right + reach, box.bottom + reach));        // the blur sees no farther
        moved_->SetOffsetX(static_cast<float>(shape.at.x));
        moved_->SetOffsetY(static_cast<float>(shape.at.y));
        moved_->SetClip(D2D1::RectF(0, 0, static_cast<float>(shape.behind.cx), static_cast<float>(shape.behind.cy)));
    }
    if (refill) {
        ground_->SetContent(onePixel(glass::solid));
        moved_->RemoveAllVisuals();
        for (const Sheet& sheet : sheets) {
            const ComPtr<IDCompositionVisual2> visual = newVisual();
            if (!visual) continue;
            visual->SetContent(sheet.pixels.Get());
            place(visual.Get(), sheet.place);
            visual->SetEffect(sheet.effect.Get());
            append(moved_.Get(), visual.Get());
        }
        sheets_ = std::move(sheets);
    }
    return true;
}

bool Backdrop::clear() {
    if (sheets_.empty()) return false;
    sheets_.clear();
    moved_->RemoveAllVisuals();
    return true;
}

// ---- the tree --------------------------------------------------------------------------------------------------

bool Stage::ensureTarget() {
    if (target_) return true;
    ComPtr<IDCompositionTarget> target;
    root_ = newVisual();
    groundVisual_ = newVisual();
    pictureVisual_ = newVisual();
    baseVisual_ = newVisual();
    if (!root_ || !groundVisual_ || !pictureVisual_ || !baseVisual_ || FAILED(composition()->CreateTargetForHwnd(hwnd_, overChildren_, &target)) ||
        FAILED(target->SetRoot(root_.Get())))
        return false;
    root_->SetOpacityMode(DCOMPOSITION_OPACITY_MODE_LAYER);    // everything fades as one
    target_ = std::move(target);
    placePicture();
    compositionChanged();
    return true;
}

Stage::Node* Stage::node(const void* layer, bool create) {
    for (auto& n : nodes_)
        if (n->layer == layer) return n.get();
    if (!create) return nullptr;
    auto n = std::make_unique<Node>();
    n->layer = layer;
    n->root = newVisual();
    n->above = newVisual();
    if (!n->root || !n->above) return nullptr;
    n->root->SetOpacityMode(DCOMPOSITION_OPACITY_MODE_LAYER);
    nodes_.push_back(std::move(n));
    return nodes_.back().get();
}

// Back to front. The last one is a veil: the blurred picture is left at `dim` over black.
std::vector<Sheet> Stage::sheets(bool withLayers) const {
    const RECT all{0, 0, client_.cx, client_.cy};
    IDXGISwapChain1* veil = onePixel({0, 0, 0, 1 - glass::dim});
    std::vector<Sheet> sheets{{onePixel(rgb(0)), cover(all)}};
    if (picture_) sheets.push_back({picture_, picturePlace_});
    if (base_) sheets.push_back({base_});
    if (withLayers)
        for (const auto& n : nodes_) {
            sheets.push_back({veil, cover(n->box), n->fade.effect()});
            sheets.push_back({n->pixels, {static_cast<float>(n->at.x), static_cast<float>(n->at.y)}, n->fade.effect()});
        }
    sheets.push_back({veil, cover(all)});
    return sheets;
}

bool Stage::showLayer(Node& n, const Part& part, const Scene& scene) {
    bool changed = replace(n.above.Get(), n.pixels, part.pixels);
    n.box = part.box;
    if (!n.built || n.at.x != part.at.x || n.at.y != part.at.y) {
        n.at = part.at;
        n.above->SetOffsetX(static_cast<float>(part.at.x));
        n.above->SetOffsetY(static_cast<float>(part.at.y));
        changed = true;
    }
    changed |= scene.blur ? n.glass.set({part.box, scene.scale, scene.client}, sheets(false)) : n.glass.clear();
    if (!n.built || n.onGlass != scene.blur) {
        n.built = true;
        n.onGlass = scene.blur;
        n.root->RemoveAllVisuals();
        if (scene.blur && n.glass.visual()) append(n.root.Get(), n.glass.visual());
        append(n.root.Get(), n.above.Get());
        changed = true;
    }
    return changed;
}

bool Stage::show(const Scene& scene) {
    if (!target_ && !picture_ && !scene.base && scene.layers.empty()) return false;          // never on the screen
    if (!ensureTarget()) return false;
    const bool resized = client_.cx != scene.client.cx || client_.cy != scene.client.cy;
    client_ = scene.client;
    bool changed = replace(groundVisual_.Get(), ground_, scene.ground ? onePixel(rgb(0)) : nullptr);
    if (ground_ && (changed || resized)) {
        place(groundVisual_.Get(), cover({0, 0, client_.cx, client_.cy}));
        changed = true;
    }
    changed |= replace(baseVisual_.Get(), base_, scene.base);

    std::vector<IDCompositionVisual2*> order;
    if (ground_) order.push_back(groundVisual_.Get());
    if (picture_) order.push_back(pictureVisual_.Get());
    if (scene.behind && scene.blur) {
        changed |= glass_.set({scene.box, scene.scale, scene.behind->client_, scene.behindAt, true}, scene.behind->sheets(true));
        if (glass_.visual()) order.push_back(glass_.visual());
    } else {
        changed |= glass_.clear();
    }
    if (base_) order.push_back(baseVisual_.Get());

    for (auto& n : nodes_) n->shown = false;
    for (const Part& part : scene.layers) {
        Node* n = node(part.layer, true);
        if (!n) continue;
        n->shown = true;
        n->position = order.size();
        changed |= showLayer(*n, part, scene);
        order.push_back(n->root.Get());
    }
    if (order != order_) {
        root_->RemoveAllVisuals();
        for (IDCompositionVisual2* visual : order) append(root_.Get(), visual);
        order_ = std::move(order);
        changed = true;
    }
    std::erase_if(nodes_, [](const auto& n) { return !n->shown; });
    std::sort(nodes_.begin(), nodes_.end(), [](const auto& a, const auto& b) { return a->position < b->position; });
    if (changed) compositionChanged();
    return changed;
}

bool Stage::setPicture(IDXGISwapChain* chain, RECT px, bool scaled) {
    if (IsRectEmpty(&px)) chain = nullptr;
    Sheet::Place at{static_cast<float>(px.left), static_cast<float>(px.top), 1, 1, static_cast<float>(px.right - px.left), static_cast<float>(px.bottom - px.top)};
    DXGI_SWAP_CHAIN_DESC desc{};
    if (chain && scaled && SUCCEEDED(chain->GetDesc(&desc)) && desc.BufferDesc.Width && desc.BufferDesc.Height) {
        at.sx = at.w / desc.BufferDesc.Width;
        at.sy = at.h / desc.BufferDesc.Height;
    }
    if (chain == picture_.Get() && (!chain || at == picturePlace_)) return false;
    picture_ = chain;
    picturePlace_ = at;
    placePicture();
    return true;
}

void Stage::placePicture() {
    if (!pictureVisual_) return;
    pictureVisual_->SetContent(picture_.Get());
    place(pictureVisual_.Get(), picturePlace_);
    compositionChanged();
}

bool Stage::fade(float opacity, int ms) {
    if (!ensureTarget() || !fade_.to(root_.Get(), opacity, ms)) return false;
    compositionChanged();
    return true;
}

bool Stage::fadeLayer(const void* layer, float opacity, int ms) {
    Node* n = node(layer, false);
    if (!n || !n->fade.to(n->root.Get(), opacity, ms)) return false;
    compositionChanged();
    return true;
}

void Stage::release() {
    if (target_) compositionChanged();
    Stage fresh;
    fresh.attach(hwnd_, overChildren_);
    *this = std::move(fresh);
}

}  // namespace ui
