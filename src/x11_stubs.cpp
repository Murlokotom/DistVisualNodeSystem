// Isolated plugin on Linux: upstream VisualNodeCore.cpp references Xlib clipboard functions in
// fallback branches that run only when no Dear ImGui context exists. In IPLUGIN the tunnel shim
// always provides a context and clipboard access goes through the host services UI tunnel; these
// hidden stubs keep the plugin free of an external libX11 dependency while returning a safe
// "no clipboard" result if the fallback is ever reached.

#include <X11/Xlib.h>

extern "C"
{
    Display* XOpenDisplay(const char*)
    {
        return nullptr;
    }

    int XCloseDisplay(Display*)
    {
        return 0;
    }

    Atom XInternAtom(Display*, const char*, Bool)
    {
        return 0;
    }

    int XSetSelectionOwner(Display*, Atom, Window, Time)
    {
        return 0;
    }

    Window XGetSelectionOwner(Display*, Atom)
    {
        return 0;
    }

    int XChangeProperty(Display*, Window, Atom, Atom, int, int, const unsigned char*, int)
    {
        return 0;
    }

    int XGetWindowProperty(Display*, Window, Atom, long, long, Bool, Atom, Atom*, int*, unsigned long*, unsigned long*, unsigned char**)
    {
        return 0;
    }

    int XFree(void*)
    {
        return 0;
    }
}
