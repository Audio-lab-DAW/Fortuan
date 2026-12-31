// SPDX-FileCopyrightText: 2026 Ilja V. Jakovliev
// SPDX-License-Identifier: GPL-3.0-or-later
// Credit must be kept: ADDITIONAL-TERMS.md (GPLv3 section 7).
// See lv2_view.h: Windows and Linux.
//  - Linux, X11: the plug-in makes a window inside ours. X11's library is loaded when it is needed, as the checks without a
//    screen do not have it.
//  - Linux, GTK 2 and 3 (Calf and other older ones): the plug-in makes a widget, which goes into a GtkPlug, GTK's window for the
//    inside of another program's. Fortuan does not use GTK itself: the plug-in brings it along, and only one of the two versions
//    fits into a process.
#include "lv2_view.h"
#ifdef _WIN32
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#elif defined(__linux__)
#include <dlfcn.h>
#include <algorithm>
#include <type_traits>
#endif

namespace al::lv2 {
#ifdef _WIN32
std::string viewReady(Ui::Kind) { return ""; }
void* viewPut(Ui::Kind, void* parent, void* widget, int& w, int& h) {
    HWND v = (HWND)widget; if (!v) return nullptr;
    if (parent && GetParent(v) != (HWND)parent) { SetWindowLongPtrW(v, GWL_STYLE, (GetWindowLongPtrW(v, GWL_STYLE) & ~(LONG_PTR)WS_POPUP) | WS_CHILD); SetParent(v, (HWND)parent); }
    RECT r; if (GetWindowRect(v, &r) && r.right > r.left && r.bottom > r.top) { w = r.right - r.left; h = r.bottom - r.top; }
    ShowWindow(v, SW_SHOWNA);
    return nullptr;
}
bool viewSize(Ui::Kind, void*, void* widget, int w, int h) { return widget && SetWindowPos((HWND)widget, nullptr, 0, 0, w, h, SWP_NOMOVE | SWP_NOZORDER | SWP_NOACTIVATE); }
void viewTake(Ui::Kind, void*, void*) {}
void viewDrop(Ui::Kind, void*) {}
void viewTurn(Ui::Kind) {}
double viewScale(void* parent) { const UINT d = parent ? GetDpiForWindow((HWND)parent) : 0; return d ? d / 96.0 : 1; }

#elif defined(__linux__)
namespace {
struct X {
    void* d = nullptr;
    void* (*open)(const char*) = nullptr;
    int (*sync)(void*, int) = nullptr, (*size)(void*, unsigned long, unsigned, unsigned) = nullptr, (*map)(void*, unsigned long) = nullptr, (*move)(void*, unsigned long, unsigned long, int, int) = nullptr;
    int (*geometry)(void*, unsigned long, unsigned long*, int*, int*, unsigned*, unsigned*, unsigned*, unsigned*) = nullptr;
    void* (*onError)(void*) = nullptr;
    X() {
        void* l = dlopen("libX11.so.6", RTLD_NOW | RTLD_LOCAL); if (!l) return;
        open = (decltype(open))dlsym(l, "XOpenDisplay"); sync = (decltype(sync))dlsym(l, "XSync"); size = (decltype(size))dlsym(l, "XResizeWindow");
        geometry = (decltype(geometry))dlsym(l, "XGetGeometry"); onError = (decltype(onError))dlsym(l, "XSetErrorHandler");
        map = (decltype(map))dlsym(l, "XMapWindow"); move = (decltype(move))dlsym(l, "XReparentWindow");
        if (open && sync && size && geometry && onError && map && move) d = open(nullptr);
    }
    static X& get() { static X* x = new X; return *x; }   // stays open: plug-ins may outlive main()
};

struct Gtk {   // one of the two versions, whichever was first
    int major = 0;
    int (*pending)() = nullptr, (*turn)(int) = nullptr, (*start)(int*, char***) = nullptr;
    void (*noLocale)() = nullptr, (*add)(void*, void*) = nullptr, (*remove)(void*, void*) = nullptr, (*show)(void*) = nullptr, (*destroy)(void*) = nullptr, (*unref)(void*) = nullptr, (*realize)(void*) = nullptr;
    void (*request)(void*, int*) = nullptr, (*preferred)(void*, int*, int*) = nullptr;
    void* (*plug)(unsigned long) = nullptr; void* (*hold)(void*) = nullptr;
    unsigned long (*id)(void*) = nullptr;
    static const char* name(int m) { return m == 2 ? "libgtk-x11-2.0.so.0" : "libgtk-3.so.0"; }
    std::string ready(int m) {
        if (major == m) return "";
        const char* other = "its window and that of another plug-in need different versions of GTK";
        if (major) return other;
        if (void* o = dlopen(name(5 - m), RTLD_NOW | RTLD_NOLOAD)) { dlclose(o); return other; }
        void* l = dlopen(name(m), RTLD_NOW | RTLD_GLOBAL);
        if (!l) return "GTK " + std::to_string(m) + " is not on this computer";
        const auto f = [l](auto& to, const char* n) { to = (std::remove_reference_t<decltype(to)>)dlsym(l, n); return to != nullptr; };
        if (!(f(pending, "gtk_events_pending") & f(turn, "gtk_main_iteration_do") & f(start, "gtk_init_check") & f(noLocale, "gtk_disable_setlocale") & f(add, "gtk_container_add") & f(remove, "gtk_container_remove")
              & f(show, "gtk_widget_show_all") & f(destroy, "gtk_widget_destroy") & f(realize, "gtk_widget_realize") & f(plug, "gtk_plug_new") & f(id, "gtk_plug_get_id") & f(hold, "g_object_ref_sink") & f(unref, "g_object_unref")
              & (m == 2 ? f(request, "gtk_widget_size_request") : f(preferred, "gtk_widget_get_preferred_size")))) return "GTK is not whole on this computer";
        noLocale();   // else numbers would get a comma in some languages, in all of Fortuan
        X& x = X::get(); if (!x.d) return "there is no X11 screen";
        void* ours = x.onError(nullptr);
        const bool ok = start(nullptr, nullptr);
        x.onError(ours);   // GTK's own ends the program at the first mistake of a plug-in
        if (!ok) return "GTK did not start";
        major = m;
        return "";
    }
    static Gtk& get() { static Gtk* g = new Gtk; return *g; }
};
bool gtk(Ui::Kind k) { return k == Ui::Gtk2 || k == Ui::Gtk3; }
}  // namespace

std::string viewReady(Ui::Kind k) { return gtk(k) ? Gtk::get().ready(k == Ui::Gtk2 ? 2 : 3) : ""; }
void* viewPut(Ui::Kind k, void* parent, void* widget, int& w, int& h) {
    if (!widget) return nullptr;
    X& x = X::get();
    if (!gtk(k)) {
        unsigned long root; int px, py; unsigned gw = 0, gh = 0, b, depth;
        if (x.d) { x.sync(x.d, 0); if (x.geometry(x.d, (unsigned long)widget, &root, &px, &py, &gw, &gh, &b, &depth) && gw > 1 && gh > 1) { w = (int)gw; h = (int)gh; } }
        return nullptr;
    }
    Gtk& g = Gtk::get();
    void* p = g.plug((unsigned long)parent);
    g.hold(widget);
    g.add(p, widget);
    g.realize(p);
    int r[2] = {0, 0};
    if (g.major == 2) g.request(p, r); else g.preferred(p, nullptr, r);
    if (r[0] > 1 && r[1] > 1) { w = std::max(w, r[0]); h = std::max(h, r[1]); }
    g.show(p);
    viewTurn(k);
    if (x.d) { x.move(x.d, g.id(p), (unsigned long)parent, 0, 0); x.map(x.d, g.id(p)); x.sync(x.d, 0); }   // (GTK leaves this to the window around it)
    viewSize(k, p, widget, w, h);
    return p;
}
bool viewSize(Ui::Kind k, void* kept, void* widget, int w, int h) {
    X& x = X::get();
    const unsigned long win = gtk(k) ? kept ? Gtk::get().id(kept) : 0 : (unsigned long)widget;
    if (!x.d || !win || w < 1 || h < 1) return false;
    x.size(x.d, win, (unsigned)w, (unsigned)h); x.sync(x.d, 0);
    return true;
}
void viewTake(Ui::Kind k, void* kept, void* widget) { if (gtk(k) && kept) Gtk::get().remove(kept, widget); }
void viewDrop(Ui::Kind k, void* kept) { if (gtk(k) && kept) { Gtk::get().destroy(kept); viewTurn(k); } }
void viewTurn(Ui::Kind k) { if (gtk(k)) { Gtk& g = Gtk::get(); for (int i = 0; i < 200 && g.pending(); i++) g.turn(0); } }
double viewScale(void*) { return 1; }

#else
std::string viewReady(Ui::Kind) { return "no windows here"; }
void* viewPut(Ui::Kind, void*, void*, int&, int&) { return nullptr; }
bool viewSize(Ui::Kind, void*, void*, int, int) { return false; }
void viewTake(Ui::Kind, void*, void*) {}
void viewDrop(Ui::Kind, void*) {}
void viewTurn(Ui::Kind) {}
double viewScale(void*) { return 1; }
#endif
}  // namespace al::lv2
