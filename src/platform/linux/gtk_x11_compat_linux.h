#pragma once

// Include this AFTER all nativeapi C++ headers: X11 headers define macros
// (None, Bool, Status, ...) that collide with C++ enum identifiers.
#include "gtk_compat_linux.h"

#ifdef GDK_WINDOWING_X11
#if NATIVEAPI_GTK4
#include <gdk/x11/gdkx.h>
#else
#include <gdk/gdkx.h>
#endif
#include <X11/Xatom.h>
#include <X11/Xlib.h>
#include <X11/Xutil.h>
#undef None
#endif
