#include "app/effects_panels.h"

#include "app/effects_pages.h"

namespace atom {
namespace {

// Two pages or more as one list; unique_ptr cannot sit in an initializer list.
template <class... P> std::vector<std::unique_ptr<EffectsPage>> pages(P... page) {
    std::vector<std::unique_ptr<EffectsPage>> all;
    (all.push_back(std::move(page)), ...);
    return all;
}

}  // namespace

struct VideoEffectsPanel::Impl { App& app; CommandHost& host; EffectsTabs* tabs = nullptr; };

VideoEffectsPanel::VideoEffectsPanel(App& app, CommandHost& host) : p_(std::make_unique<Impl>(app, host)) {}
VideoEffectsPanel::~VideoEffectsPanel() = default;

bool VideoEffectsPanel::createFor(HWND owner) {
    if (!createPanel(owner, L"Video Effects", kEffectsPanel)) return false;
    p_->tabs = root().emplace<EffectsTabs>(std::vector<std::wstring>{L"Picture", L"Rotate and crop", L"Subtitles"},
                                           pages(makePicturePage(p_->app), makeGeometryPage(p_->app), makeSubtitlePage(p_->app, p_->host)));
    p_->tabs->setBounds(content());
    refresh(kAll);
    return true;
}

void VideoEffectsPanel::refresh(uint32_t changes) { if (p_->tabs) p_->tabs->refresh(changes); }

struct AudioEffectsPanel::Impl { App& app; EffectsTabs* tabs = nullptr; };

AudioEffectsPanel::AudioEffectsPanel(App& app, CommandHost&) : p_(std::make_unique<Impl>(app)) {}
AudioEffectsPanel::~AudioEffectsPanel() = default;

bool AudioEffectsPanel::createFor(HWND owner) {
    if (!createPanel(owner, L"Audio Effects", kEffectsPanel)) return false;
    p_->tabs = root().emplace<EffectsTabs>(std::vector<std::wstring>{L"Boost", L"Equalizer"}, pages(makeBoostPage(p_->app), makeEqualizerPage(p_->app)));
    p_->tabs->setBounds(content());
    refresh(kAll);
    return true;
}

void AudioEffectsPanel::refresh(uint32_t changes) { if (p_->tabs) p_->tabs->refresh(changes); }

}  // namespace atom
