#include "app/drop_target.h"

#include "app/incoming_files.h"

namespace atom {
namespace {

FORMATETC filesFormat() { return {CF_HDROP, nullptr, DVASPECT_CONTENT, -1, TYMED_HGLOBAL}; }

}  // namespace

void DropTarget::attach(HWND hwnd) {
    if (SUCCEEDED(RegisterDragDrop(hwnd, this))) hwnd_ = hwnd;
}

void DropTarget::detach() {
    if (hwnd_) RevokeDragDrop(hwnd_);
    hwnd_ = nullptr;
}

STDMETHODIMP DropTarget::QueryInterface(REFIID id, void** object) {
    const bool known = id == IID_IUnknown || id == IID_IDropTarget;
    *object = known ? static_cast<IDropTarget*>(this) : nullptr;
    return known ? S_OK : E_NOINTERFACE;
}

STDMETHODIMP DropTarget::DragEnter(IDataObject* data, DWORD, POINTL at, DWORD* effect) {
    FORMATETC format = filesFormat();
    files_ = (*effect & DROPEFFECT_COPY) && data->QueryGetData(&format) == S_OK;
    *effect = files_ ? DROPEFFECT_COPY : DROPEFFECT_NONE;
    POINT p{at.x, at.y};
    if (!picture_) CoCreateInstance(CLSID_DragDropHelper, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&picture_));
    if (picture_) picture_->DragEnter(hwnd_, data, &p, *effect);
    if (files_) onOver(p);
    return S_OK;
}

STDMETHODIMP DropTarget::DragOver(DWORD, POINTL at, DWORD* effect) {
    *effect = files_ ? DROPEFFECT_COPY : DROPEFFECT_NONE;
    POINT p{at.x, at.y};
    if (picture_) picture_->DragOver(&p, *effect);
    if (files_) onOver(p);
    return S_OK;
}

STDMETHODIMP DropTarget::DragLeave() {
    if (picture_) picture_->DragLeave();
    if (files_) onLeave();
    return S_OK;
}

STDMETHODIMP DropTarget::Drop(IDataObject* data, DWORD, POINTL at, DWORD* effect) {
    *effect = files_ ? DROPEFFECT_COPY : DROPEFFECT_NONE;
    POINT p{at.x, at.y};
    if (picture_) picture_->Drop(data, &p, *effect);
    if (!files_) return S_OK;
    onLeave();
    FORMATETC format = filesFormat();
    STGMEDIUM medium{};
    if (FAILED(data->GetData(&format, &medium))) return S_OK;
    std::vector<std::wstring> paths = droppedPaths(static_cast<HDROP>(medium.hGlobal));
    ReleaseStgMedium(&medium);
    onDrop(p, std::move(paths));
    return S_OK;
}

}  // namespace atom
