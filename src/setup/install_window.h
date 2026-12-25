// AtomPlayerSetup.exe: installs, updates or repairs Atom Player.
#pragma once
#include <span>
#include "setup/command_line.h"
#include "setup/setup_window.h"

namespace atom::setup {

class InstallWindow : public SetupWindow {
public:
    InstallWindow(const CommandLine&, std::span<const uint8_t> payload);
    void places(const PlaceSink&) const override;          // also folder change note desktop startmenu openwith
    std::vector<Words> texts() const override;
protected:
    void addOptions() override;
    float optionsHeight() const override;
    void placeOptions(ui::Rect) override;
    void showOptions(bool) override;
    void begin() override;
    void onSucceeded(const std::wstring& remark) override;
    void onFailed(const std::wstring& reason) override;
    void onCancelled() override;
private:
    void ask(std::wstring headline, std::wstring message, std::wstring button, Action secondary = {});
    void askFirst();
    void startInstalling(bool update);
    void openPlayer();
    void setFolder(const std::wstring& chosen);
    void changeFolder();
    void describeFolder();
    bool isUpdate() const { return existing_.found && existing_.version < appVersion(); }

    const CommandLine commandLine_;
    const std::span<const uint8_t> payload_;
    const uint64_t neededBytes_;                           // 0: there is nothing to install in this program
    const ExistingInstall existing_;
    InstallOptions options_;
    FolderField* folder_ = nullptr;
    ui::PushButton* change_ = nullptr;
    Note* note_ = nullptr;
    ui::Checkbox *desktop_ = nullptr, *startMenu_ = nullptr, *openWith_ = nullptr;
};

}  // namespace atom::setup
