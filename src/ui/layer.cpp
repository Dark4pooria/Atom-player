// Layers of a window, and everything about glass that needs to know the windows.
#include <algorithm>
#include <cmath>
#include "ui/window_impl.h"

namespace ui {
namespace {

constexpr int kFrameMs = 20;                      // the compositor starts a fade with its next frame

}  // namespace

Layer::Layer(float shadow) : impl_(std::make_unique<Impl>()), shadow_(shadow) {
    visible_ = false;
    impl_->surface.setTransparent(true);
}

Layer::~Layer() = default;

void Layer::show(int ms) {
    if (visible_) return;
    visible_ = true;
    impl_->fadeInMs = ms;
    if (Window* w = window()) w->impl_->showLayer(*this, ms);
}

void Layer::hide(int ms) {
    if (!visible_ && (!impl_->leavesAt || ms > 0)) return;    // gone, or on its way
    visible_ = false;
    if (Window* w = window()) w->impl_->hideLayer(*this, ms);
}

void Layer::setBounds(Rect r) {
    const bool same = r.x == bounds_.x && r.y == bounds_.y && r.w == bounds_.w && r.h == bounds_.h;
    bounds_ = r;
    layout();
    if (!same) invalidate(r.inset(-shadow_, -shadow_));
}

void Layer::paint(Painter& p) {
    const Window* w = window();
    paintGlass(p, bounds_, shadow_, w && w->impl_->blurred);
}

// ---- layers of a window ----------------------------------------------------------------------------------------

const std::vector<Layer*>& Window::Impl::layersNow() {
    if (std::exchange(layersStale, false)) {
        layers.clear();
        const auto collect = [this](auto& recurse, Widget& w) -> void {
            for (auto& child : w.children_) {
                if (Layer* layer = child->asLayer()) layers.push_back(layer);
                else if (child->visible_) recurse(recurse, *child);
            }
        };
        if (self.root_.visible_) collect(collect, self.root_);
    }
    return layers;
}

RECT Window::Impl::areaOf(const Layer& layer) const {
    const Rect box = layer.bounds_, all = box.inset(-layer.shadow_, -layer.shadow_);
    if (box.w <= 0 || box.h <= 0) return {};
    const RECT wanted{static_cast<LONG>(std::floor(all.x * scale)), static_cast<LONG>(std::floor(all.y * scale)),
                      static_cast<LONG>(std::ceil(all.right() * scale)), static_cast<LONG>(std::ceil(all.bottom() * scale))};
    const SIZE client = clientPx();
    const RECT window{0, 0, client.cx, client.cy};
    RECT area;
    IntersectRect(&area, &wanted, &window);
    return area;
}

std::vector<Layer*> Window::Impl::layersToPaint() {
    std::vector<Layer*> stale;
    for (Layer* layer : layersNow()) {
        const Layer::Impl& l = *layer->impl_;
        const RECT area = areaOf(*layer);
        if (layer->visible_ && (l.surface.chain() ? !IsRectEmpty(&l.dirty) : !IsRectEmpty(&area))) stale.push_back(layer);
    }
    return stale;
}

HRESULT Window::Impl::paintLayer(Layer& layer, UINT vsyncs) {
    Layer::Impl& l = *layer.impl_;
    const RECT area = areaOf(layer);
    if (IsRectEmpty(&area)) {                     // it was moved out of the window
        l.inTree = false;
        l.surface.releaseBuffers();
        return S_OK;
    }
    const RECT part = std::exchange(l.dirty, {});
    const HRESULT hr = l.surface.draw(area, sizing, scale, part, vsyncs, [&](Painter& p, Rect clip) { paintTree(p, clip, layer); });
    if (FAILED(hr)) {
        l.dirty = part;
        return hr;
    }
    l.box = glassBox(layer.bounds_, scale);
    l.area = area;
    return hr;
}

void Window::Impl::showLayer(Layer& layer, int ms) {
    if (!self.hwnd_) return;
    Layer::Impl& l = *layer.impl_;
    if (std::exchange(l.leavesAt, 0) && stage.fadeLayer(&layer, 1, ms)) {     // still here
        tellPopups();
        commitComposition();
    }
    InvalidateRect(self.hwnd_, nullptr, FALSE);
}

void Window::Impl::hideLayer(Layer& layer, int ms) {
    Layer::Impl& l = *layer.impl_;
    letGo(layer);
    if (layer.visible_) return;                   // somebody has shown it again
    if (l.inTree && shown && ms > 0) {
        l.leavesAt = GetTickCount64() + ms + kFrameMs;
        stage.fadeLayer(&layer, 0, ms);
        tellPopups();
        commitComposition();
        awaitLeaving();
        return;
    }
    l.leavesAt = 0;
    l.inTree = false;
    l.surface.releaseBuffers();
    sync();
}

void Window::Impl::awaitLeaving() {
    ULONGLONG next = 0;
    for (const Layer* layer : layersNow())
        if (const ULONGLONG at = layer->impl_->leavesAt; at && (!next || at < next)) next = at;
    const ULONGLONG now = GetTickCount64();
    if (next) SetTimer(self.hwnd_, kLeaveTimer, next > now ? static_cast<UINT>(next - now) : 0, nullptr);
    else KillTimer(self.hwnd_, kLeaveTimer);
}

void Window::Impl::letLayersGo() {
    const ULONGLONG now = GetTickCount64();
    for (Layer* layer : layersNow()) {
        Layer::Impl& l = *layer->impl_;
        if (!l.leavesAt || l.leavesAt > now) continue;
        l.leavesAt = 0;
        l.inTree = false;
        l.surface.releaseBuffers();
    }
    sync();
    awaitLeaving();
}

bool Window::Impl::releaseLayers(Widget& holder) {
    bool found = false;
    for (auto& child : holder.children_) {
        found |= releaseLayers(*child);
        Layer* layer = child->asLayer();
        if (!layer) continue;
        found = true;
        layer->impl_->leavesAt = 0;
        layer->impl_->inTree = false;
        layer->impl_->surface.releaseBuffers();
    }
    layersStale |= found;
    return found;
}

// ---- the tree of the window ------------------------------------------------------------------------------------

Rect Window::Impl::popupBox() const {
    const Size s = self.size();
    return Rect{0, 0, s.w, s.h}.inset(glassMargin, glassMargin);
}

void Window::Impl::sync(bool changed) {
    if (!self.hwnd_) return;
    const HoldCommits together;                   // the popups' glass changes in the same moment
    std::vector<Layer*> entering;
    Stage::Scene scene{.client = clientPx(), .scale = scale, .blur = blurred};
    scene.ground = ground.value_or(overChildren || !baseOn || stage.hasPicture());
    if (baseOn) scene.base = surface.chain();
    if (const Window* main = glassMargin > 0 && scene.base && blurred ? mainWindow() : nullptr) {
        scene.behind = &main->impl_->stage;
        ClientToScreen(main->hwnd_, &scene.behindAt);
        ScreenToClient(self.hwnd_, &scene.behindAt);
        scene.box = glassBox(popupBox(), scale);
    }
    for (Layer* layer : layersNow()) {
        const Layer::Impl& l = *layer->impl_;
        if (!l.surface.chain() || (!layer->visible_ && !l.leavesAt)) continue;
        scene.layers.push_back({layer, l.box, {l.area.left, l.area.top}, l.surface.chain()});
        if (!l.inTree) entering.push_back(layer);
    }
    changed |= stage.show(scene);
    for (Layer* layer : entering) {
        layer->impl_->inTree = true;
        const int ms = std::exchange(layer->impl_->fadeInMs, 0);
        if (ms > 0 && stage.fadeLayer(layer, 0, 0)) stage.fadeLayer(layer, 1, ms);
    }
    if (changed) tellPopups();
}

Window* Window::Impl::mainWindow() const {
    const HWND root = GetAncestor(self.hwnd_, GA_ROOTOWNER);
    for (Window* w : allWindows())
        if (w->hwnd_ == root && w != &self) return w;
    return nullptr;
}

void Window::Impl::tellPopups() {
    for (Window* w : allWindows()) {
        if (w->impl_->glassMargin <= 0 || w->impl_->mainWindow() != &self) continue;
        w->impl_->followGlass();
        w->impl_->sync();
    }
}

// ---- blurred or solid ------------------------------------------------------------------------------------------

bool Window::Impl::canBlur() const {
    if (!glassBlurs() || !ground.value_or(true)) return false;
    if (glassMargin <= 0) return true;
    const Window* main = mainWindow();
    return main && main->impl_->shown && main->impl_->ground.value_or(true);
}

void Window::Impl::markGlass() {
    if (glassMargin > 0) dirty = kEverything;
    for (Layer* layer : layersNow()) layer->impl_->dirty = kEverything;
}

// What is drawn hides the moment in between: the blur comes first and goes last, below solid pixels.
void Window::Impl::followGlass() {
    if (!shown || !hasGlass() || canBlur() == blurred) return;         // hidden: the next paint notices
    blurred = !blurred;
    if (blurred) sync();
    markGlass();
    render(0);
}

void refreshGlass() {
    for (const bool popups : {true, false})       // their glass needs the main window's
        for (Window* w : std::vector<Window*>(allWindows()))
            if ((w->impl_->glassMargin > 0) == popups) w->impl_->followGlass();
}

}  // namespace ui
