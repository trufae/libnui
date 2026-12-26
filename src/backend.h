#ifndef NUI_BACKEND_H
#define NUI_BACKEND_H

#if defined(NUI_CFPKG)
#if (defined(CFPKG_FEATURE_COCOA) + defined(CFPKG_FEATURE_GTK4) + \
     defined(CFPKG_FEATURE_WIN32) + defined(CFPKG_FEATURE_TERM) + \
     defined(CFPKG_FEATURE_LIBVTK) + defined(CFPKG_FEATURE_SDL)) != 1
#error "Select exactly one backend with -nf <backend>"
#elif defined(CFPKG_FEATURE_COCOA)
#define NUI_BACKEND NUI_COCOA
#elif defined(CFPKG_FEATURE_GTK4)
#define NUI_BACKEND NUI_GTK4
#elif defined(CFPKG_FEATURE_WIN32)
#define NUI_BACKEND NUI_WIN32
#elif defined(CFPKG_FEATURE_SDL)
#define NUI_BACKEND NUI_SDL
#elif defined(CFPKG_FEATURE_TERM)
#define NUI_BACKEND NUI_TERM
#elif defined(CFPKG_FEATURE_LIBVTK)
#define NUI_BACKEND NUI_LIBVTK
#endif
#elif defined(NUI_SDL)
#undef NUI_SDL
#define NUI_BACKEND NUI_SDL
#elif defined(NUI_LIBVTK)
#undef NUI_LIBVTK
#define NUI_BACKEND NUI_LIBVTK
#elif defined(NUI_TERM)
#undef NUI_TERM
#define NUI_BACKEND NUI_TERM
#endif
#define NUI_GTK4 1
#define NUI_WIN32 2
#define NUI_COCOA 3
#define NUI_TERM 4
#define NUI_LIBVTK 5
#define NUI_SDL 6

#ifndef NUI_BACKEND
#if defined(__APPLE__)
#define NUI_BACKEND NUI_COCOA
#elif defined(_WIN32)
#define NUI_BACKEND NUI_WIN32
#else
#define NUI_BACKEND NUI_GTK4
#endif
#endif

#if NUI_BACKEND < NUI_GTK4 || NUI_BACKEND > NUI_SDL
#error "Unsupported NUI_BACKEND"
#endif
#endif
