// Files dragged from Explorer over a window. Takes nothing but files.
#pragma once
#include <shlobj.h>
#include <wrl/client.h>
#include <functional>
#include <string>
#include <vector>

namespace atom {

class DropTarget final : public IDropTarget {
public:
    std::function<void(POINT screen)> onOver;
    std::function<void()> onLeave;
    std::function<void(POINT screen, std::vector<std::wstring> paths)> onDrop;

    ~DropTarget() { detach(); }
    void attach(HWND);                   // needs OLE on this thread
    void detach();

    STDMETHODIMP QueryInterface(REFIID, void**) override;
    STDMETHODIMP_(ULONG) AddRef() override { return 1; }          // lives in its window's object, not by counting
    STDMETHODIMP_(ULONG) Release() override { return 1; }
    STDMETHODIMP DragEnter(IDataObject*, DWORD keys, POINTL, DWORD* effect) override;
    STDMETHODIMP DragOver(DWORD keys, POINTL, DWORD* effect) override;
    STDMETHODIMP DragLeave() override;
    STDMETHODIMP Drop(IDataObject*, DWORD keys, POINTL, DWORD* effect) override;
private:
    HWND hwnd_ = nullptr;
    bool files_ = false;
    Microsoft::WRL::ComPtr<IDropTargetHelper> picture_;           // Explorer's picture of the files under the pointer
};

}  // namespace atom
