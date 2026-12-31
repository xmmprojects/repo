/* Connects SpringBoard Home Screen icon drags to DuoDock's drop handler. */
#include <stdbool.h>
#include <stddef.h>
typedef void *id, *SEL, *Class, *Method, *IMP;
typedef struct { double x, y; } Point;
extern Class objc_getClass(const char *);
extern SEL sel_registerName(const char *);
extern Method class_getInstanceMethod(Class, SEL);
extern IMP class_replaceMethod(Class, SEL, IMP, const char *);
extern IMP method_getImplementation(Method);
extern void objc_msgSend(void);
extern id objc_retain(id);
extern void objc_release(id);
extern void *dlopen(const char *, int);
extern void *dlsym(void *, const char *);

#define SELF_(n) sel_registerName(n)
#define SEND(ret, ...) ((ret (*)(id, SEL, ##__VA_ARGS__))objc_msgSend)

static id dragWindow, dragApp;
static Point lastPoint;

static void *duo(const char *name) {
    void *h = dlopen("/var/jb/Library/MobileSubstrate/DynamicLibraries/DuoDock.dylib", 0x1 | 0x8);
    return dlsym(h ? h : (void *)-2, name);
}
static bool responds(id o, const char *s) {
    return o && SEND(bool, SEL)(o, SELF_("respondsToSelector:"), SELF_(s));
}
static void track(id session) {
    if (!dragWindow) return;
    Point p = SEND(Point, id)(session, SELF_("locationInView:"), dragWindow);
    id screen = SEND(id)(objc_getClass("UIScreen"), SELF_("mainScreen"));
    id space = SEND(id)(screen, SELF_("coordinateSpace"));
    lastPoint = SEND(Point, Point, id)(dragWindow, SELF_("convertPoint:toCoordinateSpace:"), p, space);
}
static void finish(bool drop) {
    if (!dragWindow) return;
    void (*dragging)(bool) = duo("DDOverlayDragging");
    void (*dropper)(id, Point) = duo("DDOverlayDrop");
    if (drop && dragApp && dropper) dropper(dragApp, lastPoint);
    if (dragging) dragging(false);
    if (dragApp) objc_release(dragApp);
    objc_release(dragWindow);
    dragApp = dragWindow = NULL;
}

static IMP oBegin, oMove, oWillEnd, oDidEnd;

static void hBegin(id self, SEL cmd, id interaction, id session) {
    if (oBegin) ((void (*)(id, SEL, id, id))oBegin)(self, cmd, interaction, session);
    finish(false);
    id icon = responds(self, "icon") ? SEND(id)(self, SELF_("icon")) : NULL;
    id app = responds(icon, "applicationBundleID") ? SEND(id)(icon, SELF_("applicationBundleID")) : NULL;
    id window = SEND(id)(self, SELF_("window"));
    if (!app || !window) return;
    dragApp = objc_retain(app);
    dragWindow = objc_retain(window);
    track(session);
    void (*dragging)(bool) = duo("DDOverlayDragging");
    if (dragging) dragging(true);
}
static void hMove(id self, SEL cmd, id interaction, id session) {
    if (oMove) ((void (*)(id, SEL, id, id))oMove)(self, cmd, interaction, session);
    track(session);
}
static void hWillEnd(id self, SEL cmd, id interaction, id session, unsigned long op) {
    track(session);
    finish(true);
    if (oWillEnd) ((void (*)(id, SEL, id, id, unsigned long))oWillEnd)(self, cmd, interaction, session, op);
}
static void hDidEnd(id self, SEL cmd, id interaction, id session, unsigned long op) {
    finish(true);
    if (oDidEnd) ((void (*)(id, SEL, id, id, unsigned long))oDidEnd)(self, cmd, interaction, session, op);
}
static IMP hook(Class c, const char *name, void *fn, const char *types) {
    SEL s = SELF_(name);
    Method m = class_getInstanceMethod(c, s);
    IMP old = m ? method_getImplementation(m) : NULL;
    class_replaceMethod(c, s, (IMP)fn, types);
    return old;
}

typedef struct { double top, left, bottom, right; } Insets;
extern void *CFStringCreateWithCString(const void *, const char *, unsigned);
extern id CFPreferencesCopyAppValue(const void *, const void *);
extern void CFPreferencesSetAppValue(const void *, const void *, const void *);
extern void CFRelease(const void *);
#define CFSTR_(s) CFStringCreateWithCString(0, s, 0x08000100)
static long pref(const char *key, long fallback) {
    id v = CFPreferencesCopyAppValue(CFSTR_(key), CFSTR_("com.duodock.prefs"));
    long r = v ? SEND(long)(v, SELF_("integerValue")) : fallback;
    if (v) CFRelease(v);
    return r;
}
static void setPref(const char *key, long value) {
    id n = SEND(id, long)(objc_getClass("NSNumber"), SELF_("numberWithLong:"), value);
    CFPreferencesSetAppValue(CFSTR_(key), n, CFSTR_("com.duodock.prefs"));
}
static id str(const char *s) {
    return SEND(id, const char *)(objc_getClass("NSString"), SELF_("stringWithUTF8String:"), s);
}
static id invocation(id target, const char *sel) {
    id sig = SEND(id, SEL)(target, SELF_("methodSignatureForSelector:"), SELF_(sel));
    if (!sig) return NULL;
    id inv = SEND(id, id)(objc_getClass("NSInvocation"), SELF_("invocationWithMethodSignature:"), sig);
    SEND(void, SEL)(inv, SELF_("setSelector:"), SELF_(sel));
    return inv;
}
/* every widget size becomes 3 columns x 2 rows, the space of 6 apps */
static void shrinkWidgets(id cfg) {
    if (!responds(cfg, "iconGridSizeClassSizes") || !responds(cfg, "setIconGridSizeClassSizes:")) return;
    id get = invocation(cfg, "iconGridSizeClassSizes");
    id set = invocation(cfg, "setIconGridSizeClassSizes:");
    if (!get || !set) return;
    unsigned long len = SEND(unsigned long)(SEND(id)(get, SELF_("methodSignature")), SELF_("methodReturnLength"));
    unsigned short sizes[32] = {0};
    if (!len || len > sizeof(sizes) || len % 4) return;
    SEND(void, id)(get, SELF_("invokeWithTarget:"), cfg);
    SEND(void, void *)(get, SELF_("getReturnValue:"), sizes);
    for (unsigned long i = 0; i < len / 2; i += 2)
        if (sizes[i] && sizes[i + 1]) { sizes[i] = 3; sizes[i + 1] = 2; }
    SEND(void, void *, long)(set, SELF_("setArgument:atIndex:"), sizes, 2);
    SEND(void, id)(set, SELF_("invokeWithTarget:"), cfg);
}
static IMP oLayoutFor;
static bool leftSide;
static id hLayoutFor(id self, SEL cmd, id location) {
    id layout = ((id (*)(id, SEL, id))oLayoutFor)(self, cmd, location);
    if (!location || !responds(layout, "layoutConfiguration")) return layout;
    if (!SEND(bool, id)(location, SELF_("hasPrefix:"), str("SBIconLocationRoot"))) return layout;
    if (SEND(bool, id)(location, SELF_("containsString:"), str("Dock"))) return layout;
    id cfg = SEND(id)(layout, SELF_("layoutConfiguration"));
    if (!responds(cfg, "setNumberOfPortraitColumns:") || !responds(cfg, "setPortraitLayoutInsets:")) return layout;
    SEND(void, unsigned long)(cfg, SELF_("setNumberOfPortraitColumns:"), 3);
    Insets in = SEND(Insets)(cfg, SELF_("portraitLayoutInsets"));
    in.left = leftSide ? 112 : 18;
    in.right = leftSide ? 18 : 112;
    SEND(void, Insets)(cfg, SELF_("setPortraitLayoutInsets:"), in);
    shrinkWidgets(cfg);
    return layout;
}
__attribute__((constructor)) static void start(void) {
    dlopen("/System/Library/PrivateFrameworks/SpringBoardHome.framework/SpringBoardHome", 0x2);
    if (!pref("enabled", 0)) return;
    dlopen("/var/jb/Library/MobileSubstrate/DynamicLibraries/DuoDock.dylib", 0xA);
    leftSide = pref("side", 1) == 0;
    if (pref("style", 0) == 0) setPref("style", 1);   /* Dark instead of Glass */
    if (pref("corner", -1) < 0) setPref("corner", 20);
    Class p = objc_getClass("SBHDefaultIconListLayoutProvider");
    if (p) oLayoutFor = hook(p, "layoutForIconLocation:", hLayoutFor, "@24@0:8@16");
    Class c = objc_getClass("SBIconView");
    if (!c) return;
    oBegin = hook(c, "dragInteraction:sessionWillBegin:", hBegin, "v32@0:8@16@24");
    oMove = hook(c, "dragInteraction:sessionDidMove:", hMove, "v32@0:8@16@24");
    oWillEnd = hook(c, "dragInteraction:session:willEndWithOperation:", hWillEnd, "v40@0:8@16@24Q32");
    oDidEnd = hook(c, "dragInteraction:session:didEndWithOperation:", hDidEnd, "v40@0:8@16@24Q32");
}
