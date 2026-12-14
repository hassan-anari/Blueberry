/* bb_director.dll image unload (PH05-DS-I01, finding L005 on Windows): the engine links winpthreads statically, so its
 * three static mutexes (bb3d_sys VFS mounts, dir_assets live count, dir_view sessions/frames) own Win32 objects that the
 * process would keep after FreeLibrary - 3 handles per load/unload cycle. They are destroyed here when the image is
 * unloaded by FreeLibrary (lpReserved == NULL); at process exit nothing is done. The host only unloads an idle module
 * (no session, no frame, no running call), so no lock can be held at this point. Not compiled for other platforms. */
#if defined(_WIN32)
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
void bb3d_sys_unload(void);
void dir_assets_unload(void);
void dir_view_unload(void);
BOOL WINAPI DllMain(HINSTANCE inst, DWORD reason, LPVOID reserved);
BOOL WINAPI DllMain(HINSTANCE inst, DWORD reason, LPVOID reserved) {
    (void)inst;
    if (reason == DLL_PROCESS_DETACH && reserved == NULL) { dir_view_unload(); dir_assets_unload(); bb3d_sys_unload(); }
    return TRUE;
}
#else
typedef int dir_dllmain_unused;
#endif
