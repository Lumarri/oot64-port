// SPDX-License-Identifier: GPL-3.0-or-later
#include "egl_probe_context.h"
#include <EGL/eglext.h>
#include <GLES3/gl32.h>
#include <stdexcept>

namespace Mm3d::Android {
EglProbeContext::~EglProbeContext() {
    if (context_!=EGL_NO_CONTEXT && eglGetCurrentContext()==context_)
        eglMakeCurrent(display_,EGL_NO_SURFACE,EGL_NO_SURFACE,EGL_NO_CONTEXT);
    if (context_!=EGL_NO_CONTEXT) eglDestroyContext(display_,context_);
    if (surface_!=EGL_NO_SURFACE) eglDestroySurface(display_,surface_);
    if (initialized_) eglTerminate(display_);
}
bool EglProbeContext::Initialize(std::string* error) {
    if (error) error->clear();
    const auto require=[](bool ok,const char* message) { if (!ok) throw std::runtime_error(message); };
    try {
        require(!initialized_ && context_==EGL_NO_CONTEXT && eglGetCurrentContext()==EGL_NO_CONTEXT,
                "Offscreen probe needs a fresh EGL host");
        display_=eglGetDisplay(EGL_DEFAULT_DISPLAY);
        require(display_!=EGL_NO_DISPLAY,"First draw: eglGetDisplay failed");
        require(eglInitialize(display_,nullptr,nullptr),"First draw: eglInitialize failed");
        initialized_=true;
        require(eglBindAPI(EGL_OPENGL_ES_API),"First draw: eglBindAPI failed");
        const EGLint attributes[]{EGL_SURFACE_TYPE,EGL_PBUFFER_BIT,EGL_RENDERABLE_TYPE,EGL_OPENGL_ES3_BIT_KHR,
            EGL_RED_SIZE,8,EGL_GREEN_SIZE,8,EGL_BLUE_SIZE,8,EGL_ALPHA_SIZE,8,EGL_NONE};
        EGLConfig config{}; EGLint count=0;
        require(eglChooseConfig(display_,attributes,&config,1,&count)&&count==1,"First draw: no GLES3 pbuffer config");
        const EGLint extent[]{EGL_WIDTH,64,EGL_HEIGHT,64,EGL_NONE};
        surface_=eglCreatePbufferSurface(display_,config,extent);
        require(surface_!=EGL_NO_SURFACE,"First draw: pbuffer creation failed");
        const EGLint version[]{EGL_CONTEXT_MAJOR_VERSION_KHR,3,EGL_CONTEXT_MINOR_VERSION_KHR,2,EGL_NONE};
        context_=eglCreateContext(display_,config,EGL_NO_CONTEXT,version);
        require(context_!=EGL_NO_CONTEXT,"First draw: GLES 3.2 context creation failed");
        require(eglMakeCurrent(display_,surface_,surface_,context_),"First draw: eglMakeCurrent failed");
        GLint major=0,minor=0;
        glGetIntegerv(GL_MAJOR_VERSION,&major); glGetIntegerv(GL_MINOR_VERSION,&minor);
        require(glGetError()==GL_NO_ERROR && (major>3 || (major==3&&minor>=2)),"First draw: GLES 3.2 is unavailable");
        return true;
    } catch (const std::exception& failure) {
        if (error) *error=failure.what();
        return false;
    }
}
}
