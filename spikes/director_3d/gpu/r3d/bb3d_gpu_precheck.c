/* WGL capability precheck for the optional R3D GPU backend (Phase 01R-B). Runs BEFORE raylib/R3D are initialised: it
 * creates a throw-away hidden window + legacy WGL context, reads GL_VERSION/GL_RENDERER/GL_EXTENSIONS and destroys
 * everything again, so an unsupported driver (e.g. Windows "GDI Generic" OpenGL 1.1) is rejected without ever entering
 * R3D's GL 3.3 code paths. Separate translation unit because <windows.h> and raylib.h cannot be included together. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "../../include/director_3d_gpu.h"
#if defined(_WIN32)
#define BB3D_GLAPI __stdcall
#else
#define BB3D_GLAPI
#endif
#if defined(_WIN32)
#include <windows.h>
extern const unsigned char *BB3D_GLAPI glGetString(unsigned int name);
int bb3d_gpu_precheck_impl(bb3d_gpu_caps *c, char *err, size_t ec) {
    WNDCLASSA wc; HWND h; HDC dc; PIXELFORMATDESCRIPTOR pfd; int pf; HGLRC rc; const char *ver, *ext; int ok = -1;
    memset(&wc, 0, sizeof wc); wc.lpfnWndProc = DefWindowProcA; wc.hInstance = GetModuleHandleA(NULL); wc.lpszClassName = "bb3d_gpu_probe";
    RegisterClassA(&wc);
    h = CreateWindowA("bb3d_gpu_probe", "", WS_OVERLAPPEDWINDOW, 0, 0, 16, 16, NULL, NULL, wc.hInstance, NULL);
    if (!h) { snprintf(err, ec, "probe window failed"); return -1; }
    dc = GetDC(h); memset(&pfd, 0, sizeof pfd); pfd.nSize = sizeof pfd; pfd.nVersion = 1;
    pfd.dwFlags = PFD_DRAW_TO_WINDOW | PFD_SUPPORT_OPENGL | PFD_DOUBLEBUFFER; pfd.iPixelType = PFD_TYPE_RGBA; pfd.cColorBits = 32; pfd.cDepthBits = 24;
    pf = ChoosePixelFormat(dc, &pfd);
    if (pf && SetPixelFormat(dc, pf, &pfd) && (rc = wglCreateContext(dc)) != NULL) {
        if (wglMakeCurrent(dc, rc)) {
            const char *vn = (const char *)glGetString(0x1F00), *rn = (const char *)glGetString(0x1F01);
            ver = (const char *)glGetString(0x1F02); ext = (const char *)glGetString(0x1F03);
            snprintf(c->vendor, sizeof c->vendor, "%s", vn ? vn : "?"); snprintf(c->renderer, sizeof c->renderer, "%s", rn ? rn : "?");
            snprintf(c->version, sizeof c->version, "%s", ver ? ver : "?");
            if (ver) sscanf(ver, "%d.%d", &c->gl_major, &c->gl_minor);
            c->cube_map_array = (ext && strstr(ext, "GL_ARB_texture_cube_map_array")) || c->gl_major * 10 + c->gl_minor >= 40;
            c->software = rn && (strstr(rn, "GDI Generic") || strstr(rn, "llvmpipe") || strstr(rn, "softpipe") || strstr(rn, "Basic Render"));
            if (c->gl_major * 10 + c->gl_minor < 33) snprintf(err, ec, "OpenGL %d.%d < 3.3 (%s)", c->gl_major, c->gl_minor, c->renderer);
            else if (!c->cube_map_array) snprintf(err, ec, "GL_ARB_texture_cube_map_array missing (%s)", c->renderer);
            else ok = 0;
            wglMakeCurrent(NULL, NULL);
        } else snprintf(err, ec, "wglMakeCurrent failed");
        wglDeleteContext(rc);
    } else snprintf(err, ec, "no OpenGL pixel format / context (no GL driver)");
    ReleaseDC(h, dc); DestroyWindow(h); UnregisterClassA("bb3d_gpu_probe", wc.hInstance);
    return ok;
}
#else
int bb3d_gpu_precheck_impl(bb3d_gpu_caps *c, char *err, size_t ec) {
    /* Linux/X11 (development only): raylib's GLFW reports failure without crashing; the real check runs after init. */
    (void)c; if (!getenv("DISPLAY") && !getenv("WAYLAND_DISPLAY")) { snprintf(err, ec, "no display"); return -1; }
    return 0;
}
#endif
