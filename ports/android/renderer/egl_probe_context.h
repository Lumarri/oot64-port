// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include <EGL/egl.h>
#include <string>

namespace Mm3d::Android {
// Standalone offscreen diagnostic; do not create inside another EGL host.
class EglProbeContext final {
public:
    ~EglProbeContext();
    EglProbeContext()=default;
    EglProbeContext(const EglProbeContext&)=delete;
    EglProbeContext& operator=(const EglProbeContext&)=delete;
    bool Initialize(std::string* error);
private:
    EGLDisplay display_=EGL_NO_DISPLAY;
    EGLContext context_=EGL_NO_CONTEXT;
    EGLSurface surface_=EGL_NO_SURFACE;
    bool initialized_=false;
};
}
