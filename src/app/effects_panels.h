// Floating panels: "Video Effects" (Picture, Rotate and crop, Subtitles) and "Audio Effects" (boost and equalizer on one page).
#pragma once
#include "app/app.h"
#include "app/commands.h"
#include "ui/panel.h"
#include "ui/widgets.h"

namespace atom {
class VideoEffectsPanel : public ui::Panel {
public:
    VideoEffectsPanel(App&, CommandHost&);  ~VideoEffectsPanel() override;
    bool createFor(HWND owner);
    void refresh(uint32_t changes);
private:
    struct Impl; std::unique_ptr<Impl> p_;
};
class AudioEffectsPanel : public ui::Panel {
public:
    AudioEffectsPanel(App&, CommandHost&);  ~AudioEffectsPanel() override;
    bool createFor(HWND owner);
    void refresh(uint32_t changes);
private:
    struct Impl; std::unique_ptr<Impl> p_;
};
}  // namespace atom
