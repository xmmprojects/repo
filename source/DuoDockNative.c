/* Turns Apple's own SBDockView into the side dock, so drag and drop is stock iOS. */
#include <stdbool.h>
#include <stddef.h>
typedef void *id, *SEL, *Class, *Method, *IMP;
typedef struct { double x, y, w, h; } Rect;
typedef struct { double top, left, bottom, right; } Insets;
extern Class objc_getClass(const char *);
extern SEL sel_registerName(const char *);
extern Method class_getInstanceMethod(Class, SEL);
extern IMP class_replaceMethod(Class, SEL, IMP, const char *);
extern IMP method_getImplementation(Method);
extern void objc_msgSend(void);
extern void *dlopen(const char *, int);
extern void *CFStringCreateWithCString(const void *, const char *, unsigned);
extern id CFPreferencesCopyAppValue(const void *, const void *);
extern void CFRelease(const void *);

#define S(n) sel_registerName(n)
#define SEND(ret, ...) ((ret (*)(id, SEL, ##__VA_ARGS__))objc_msgSend)

static bool leftSide;
static IMP viewSetHidden, viewSetFrame, oDockLayout, oLayoutFor;

static long pref(const char *key, long fallback) {
    void *k = CFStringCreateWithCString(0, key, 0x08000100);
    void *app = CFStringCreateWithCString(0, "com.duodock.prefs", 0x08000100);
    id v = CFPreferencesCopyAppValue(k, app);
    long r = v ? SEND(long)(v, S("integerValue")) : fallback;
    if (v) CFRelease(v);
    CFRelease(k); CFRelease(app);
    return r;
}
static bool responds(id o, const char *s) {
    return o && SEND(bool, SEL)(o, S("respondsToSelector:"), S(s));
}
static id color(double white, double alpha) {
    return SEND(id, double, double)(objc_getClass("UIColor"), S("colorWithWhite:alpha:"), white, alpha);
}
static Rect screen(void) {
    id s = SEND(id)(objc_getClass("UIScreen"), S("mainScreen"));
    return SEND(Rect)(s, S("bounds"));
}
static Rect dockFrame(void) {
    Rect s = screen();
    Rect f = { leftSide ? 8 : s.w - 92, (s.h - 340) / 2, 84, 340 };
    return f;
}
static void setFrame(id view, Rect r) {
    ((void (*)(id, SEL, Rect))viewSetFrame)(view, S("setFrame:"), r);
}
static void show(id view) {
    ((void (*)(id, SEL, bool))viewSetHidden)(view, S("setHidden:"), false);
    SEND(void, double)(view, S("setAlpha:"), 1);
}

static void hDockHidden(id self, SEL cmd, bool hidden) {
    ((void (*)(id, SEL, bool))viewSetHidden)(self, cmd, hidden);
}
static void hDockFrame(id self, SEL cmd, Rect ignored) {
    Rect s = screen();
    if (s.h > s.w) setFrame(self, dockFrame());
    else setFrame(self, ignored);
}
static void hDockLayout(id self, SEL cmd) {
    if (oDockLayout) ((void (*)(id, SEL))oDockLayout)(self, cmd);
    Rect s = screen();
    if (s.h < s.w) return;
    setFrame(self, dockFrame());
    show(self);
    /* no glass: drop the system material and paint a plain rounded rectangle */
    if (responds(self, "backgroundView")) {
        id bg = SEND(id)(self, S("backgroundView"));
        if (bg) ((void (*)(id, SEL, bool))viewSetHidden)(bg, S("setHidden:"), true);
    }
    SEND(void, id)(self, S("setBackgroundColor:"), color(0.11, 0.94));
    id layer = SEND(id)(self, S("layer"));
    SEND(void, double)(layer, S("setCornerRadius:"), 22);
    if (responds(self, "dockListView")) {
        id list = SEND(id)(self, S("dockListView"));
        if (list) {
            Rect inside = { 0, 0, 84, 340 };
            setFrame(list, inside);
            show(list);
            SEND(void)(list, S("layoutIconsNow"));
        }
    }
}
static id hLayoutFor(id self, SEL cmd, id location) {
    id layout = ((id (*)(id, SEL, id))oLayoutFor)(self, cmd, location);
    if (!location || !responds(layout, "layoutConfiguration")) return layout;
    bool dock = SEND(bool, id)(location, S("containsString:"), (id)0 ? 0 : SEND(id, const char *)(objc_getClass("NSString"), S("stringWithUTF8String:"), "Dock"));
    bool root = SEND(bool, id)(location, S("hasPrefix:"), SEND(id, const char *)(objc_getClass("NSString"), S("stringWithUTF8String:"), "SBIconLocationRoot"));
    if (!dock && !root) return layout;
    id cfg = SEND(id)(layout, S("layoutConfiguration"));
    if (!responds(cfg, "setNumberOfPortraitColumns:") || !responds(cfg, "setPortraitLayoutInsets:")) return layout;
    Insets in = SEND(Insets)(cfg, S("portraitLayoutInsets"));
    if (dock) {
        SEND(void, unsigned long)(cfg, S("setNumberOfPortraitColumns:"), 1);
        SEND(void, unsigned long)(cfg, S("setNumberOfPortraitRows:"), 4);
        Insets d = { 14, 12, 14, 12 };
        in = d;
    } else {
        SEND(void, unsigned long)(cfg, S("setNumberOfPortraitColumns:"), 3);
        in.left = leftSide ? 138 : 18;
        in.right = leftSide ? 18 : 138;
    }
    SEND(void, Insets)(cfg, S("setPortraitLayoutInsets:"), in);
    return layout;
}
/* park DuoDock's old drawn dock off screen */
static void hOldFrame(id self, SEL cmd, Rect r) { r.x = -10000; setFrame(self, r); }
static void hOldCenter(id self, SEL cmd, double x, double y) {
    Rect r = { -10000, 0, 1, 1 };
    setFrame(self, r);
}
static bool hOldInside(id self, SEL cmd, double x, double y, id event) { return false; }

static IMP hook(const char *cls, const char *name, void *fn, const char *types) {
    Class c = objc_getClass(cls);
    if (!c) return NULL;
    Method m = class_getInstanceMethod(c, S(name));
    IMP old = m ? method_getImplementation(m) : NULL;
    class_replaceMethod(c, S(name), (IMP)fn, types);
    return old;
}
__attribute__((constructor)) static void start(void) {
    if (!pref("enabled", 0)) return;
    dlopen("/System/Library/PrivateFrameworks/SpringBoardHome.framework/SpringBoardHome", 0x2);
    dlopen("/var/jb/Library/MobileSubstrate/DynamicLibraries/DuoDock.dylib", 0xA);
    leftSide = pref("side", 1) == 0;
    Class view = objc_getClass("UIView");
    viewSetHidden = method_getImplementation(class_getInstanceMethod(view, S("setHidden:")));
    viewSetFrame = method_getImplementation(class_getInstanceMethod(view, S("setFrame:")));
    hook("SBDockView", "setHidden:", hDockHidden, "v20@0:8B16");
    hook("SBDockView", "setFrame:", hDockFrame, "v48@0:8{CGRect={CGPoint=dd}{CGSize=dd}}16");
    oDockLayout = hook("SBDockView", "layoutSubviews", hDockLayout, "v16@0:8");
    oLayoutFor = hook("SBHDefaultIconListLayoutProvider", "layoutForIconLocation:", hLayoutFor, "@24@0:8@16");
    hook("DDDockView", "setFrame:", hOldFrame, "v48@0:8{CGRect={CGPoint=dd}{CGSize=dd}}16");
    hook("DDDockView", "setCenter:", hOldCenter, "v32@0:8{CGPoint=dd}16");
    hook("DDDockView", "pointInside:withEvent:", hOldInside, "B40@0:8{CGPoint=dd}16@32");
}
