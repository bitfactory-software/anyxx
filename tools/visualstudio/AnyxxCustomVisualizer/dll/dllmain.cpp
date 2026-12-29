#include "stdafx.h"
#include "resource.h"
#include "dllmain.h"

CAnyxxCustomVisualizerModule _AtlModule;

extern "C" BOOL WINAPI DllMain(HINSTANCE hInstance, DWORD dwReason,
								LPVOID lpReserved) {
  hInstance;
  return _AtlModule.DllMain(dwReason, lpReserved);
}

__control_entrypoint(DllExport)
STDAPI DllCanUnloadNow(void) {
  return _AtlModule.DllCanUnloadNow();
}

_Check_return_
STDAPI DllGetClassObject(_In_ REFCLSID rclsid, _In_ REFIID riid,
						 _Outptr_ LPVOID FAR* ppv) {
  return _AtlModule.DllGetClassObject(rclsid, riid, ppv);
}
