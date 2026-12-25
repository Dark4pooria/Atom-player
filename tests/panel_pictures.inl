// The states of app_preview that show an effects panel: video-effects[-1|-2|-off], audio-effects[-1|-off]
// (a number is the tab; off: without a video, or with the equalizer switched off).

namespace {

void pickTab(Preview& p, ui::Panel& panel, int tab) {
    const float x[] = {-100, 0, 100}, two[] = {-40, 40};
    panel.show();
    const bool three = &panel == &p.video;
    const ui::Point at{20 + 202 + (three ? x[tab] : two[tab]), 20 + 22 + 23};
    const LPARAM where = MAKELPARAM(std::lround(at.x * panel.scale()), std::lround(at.y * panel.scale()));
    SendMessageW(panel.hwnd(), WM_LBUTTONDOWN, MK_LBUTTON, where);
    SendMessageW(panel.hwnd(), WM_LBUTTONUP, 0, where);
}

// Opens the panel that the state names, over the playing sample files, and returns its window. Null: not a state of a panel.
HWND enterPanel(Preview& p, const std::wstring& state) {
    const auto is = [&](const wchar_t* prefix) { return state.starts_with(prefix); };
    if (is(L"video-effects")) {
        VideoEffects fx = p.app.effects();
        fx.picture = {.brightness = 12, .contrast = -8, .saturation = 35, .gamma = 0, .hue = -100};
        fx.mirrorH = true;
        fx.rotation = 90;
        fx.crop = {.left = 0.12, .bottom = 0.05};
        fx.subtitleDelay = -0.15;
        if (state != L"video-effects-off") p.app.setEffects(fx);
        else p.app.stop();
        pickTab(p, p.video, is(L"video-effects-2") ? 2 : is(L"video-effects-1") || is(L"video-effects-off") ? 1 : 0);
        return p.video.hwnd();
    }
    if (is(L"audio-effects")) {
        AudioSettings a{.volume = 135};
        if (state == L"audio-effects-1") a.eqEnabled = true, a.preampDb = eqPresets()[14].preampDb, a.bandsDb = eqPresets()[14].bandsDb;
        p.app.setAudio(a);
        pickTab(p, p.audio, is(L"audio-effects-") ? 1 : 0);
        return p.audio.hwnd();
    }
    return nullptr;
}

}  // namespace
