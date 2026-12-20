#include "core/hardening.h"
#include <windows.h>

namespace atom {

void hardenProcess() {
    // /DEPENDENTLOADFLAG protects the DLLs a program is linked with; this protects the ones that are loaded later.
    SetDefaultDllDirectories(LOAD_LIBRARY_SEARCH_SYSTEM32);
    SetDllDirectoryW(L"");
    HeapSetInformation(nullptr, HeapEnableTerminationOnCorruption, nullptr, 0);

    PROCESS_MITIGATION_EXTENSION_POINT_DISABLE_POLICY extensionPoints{};
    extensionPoints.DisableExtensionPoints = 1;            // AppInit DLLs, hooks of other programs, input methods from before Windows 8
    SetProcessMitigationPolicy(ProcessExtensionPointDisablePolicy, &extensionPoints, sizeof extensionPoints);

    PROCESS_MITIGATION_IMAGE_LOAD_POLICY images{};
    images.NoRemoteImages = 1;
    images.NoLowMandatoryLabelImages = 1;
    images.PreferSystem32Images = 1;
    SetProcessMitigationPolicy(ProcessImageLoadPolicy, &images, sizeof images);
}

}  // namespace atom
