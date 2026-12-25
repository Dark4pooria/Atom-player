// Uninstall.exe: removes Atom Player.
#pragma once
#include "setup/setup_window.h"

namespace atom::setup {

class RemoveWindow : public SetupWindow {
public:
    explicit RemoveWindow(std::wstring folder) : SetupWindow(L"Remove Atom Player", {480, 340}), folder_(std::move(folder)) {}
    void places(const PlaceSink&) const override;          // also settings
    std::vector<Words> texts() const override;
protected:
    void addOptions() override;
    float optionsHeight() const override { return 22; }
    void placeOptions(ui::Rect) override;
    void showOptions(bool) override;
    void begin() override;
    void onSucceeded(const std::wstring& remark) override;
    void onFailed(const std::wstring& reason) override;
    void onCancelled() override { begin(); }
private:
    void startRemoving();

    const std::wstring folder_;
    ui::Checkbox* settings_ = nullptr;
};

}  // namespace atom::setup
