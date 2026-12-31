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

typedef struct { double x, y, w, h; } Rect;
extern Class object_getClass(id);
extern Class class_getSuperclass(Class);
extern void *fopen(const char *, const char *);
extern int fprintf(void *, const char *, ...);
extern int fclose(void *);
static void note(const char *what, id obj, Point p) {
    void *f = fopen("/var/mobile/Documents/duodock-drag.log", "a");
    if (!f) return;
    const char *s = obj ? SEND(const char *)(SEND(id)(obj, SELF_("description")), SELF_("UTF8String")) : "-";
    fprintf(f, "%s | %.120s | %.0f %.0f\n", what, s, p.x, p.y);
    fclose(f);
}
static bool responds(id o, const char *s) {
    return o && SEND(bool, SEL)(o, SELF_("respondsToSelector:"), SELF_(s));
}
static id dragWindow, dragApp, overlay, dockView;
static Point lastPoint;
static bool moved;
static void *duo(const char *name) {
    void *h = dlopen("/var/jb/Library/MobileSubstrate/DynamicLibraries/DuoDock.dylib", 0x1 | 0x8);
    return dlsym(h ? h : (void *)-2, name);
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
static IMP hook(Class c, const char *name, void *fn, const char *types) {
    SEL s = SELF_(name);
    Method m = class_getInstanceMethod(c, s);
    IMP old = m ? method_getImplementation(m) : NULL;
    class_replaceMethod(c, s, (IMP)fn, types);
    return old;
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
    in.left = leftSide ? 100 : 14;
    in.right = leftSide ? 14 : 100;
    in.top = 36;      /* widgets sit higher */
    in.bottom = 40;   /* more height for the rows */
    SEND(void, Insets)(cfg, SELF_("setPortraitLayoutInsets:"), in);
    shrinkWidgets(cfg);
    return layout;
}
extern void CFPreferencesAppSynchronize(const void *);

static void track(id session) {
    if (!dragWindow) return;
    Point p = SEND(Point, id)(session, SELF_("locationInView:"), dragWindow);
    id screen = SEND(id)(objc_getClass("UIScreen"), SELF_("mainScreen"));
    id space = SEND(id)(screen, SELF_("coordinateSpace"));
    lastPoint = SEND(Point, Point, id)(dragWindow, SELF_("convertPoint:toCoordinateSpace:"), p, space);
}
/* our own drop: no dependence on the dock's visibility checks */
static void drop(void) {
    if (!dockView || !overlay) { note("no dock found", NULL, lastPoint); return; }
    id screen = SEND(id)(objc_getClass("UIScreen"), SELF_("mainScreen"));
    id space = SEND(id)(screen, SELF_("coordinateSpace"));
    Rect b = SEND(Rect)(dockView, SELF_("bounds"));
    Rect r = SEND(Rect, Rect, id)(dockView, SELF_("convertRect:toCoordinateSpace:"), b, space);
    Point corner = { r.x, r.y };
    note("dock at", NULL, corner);
    if (lastPoint.x < r.x - 35 || lastPoint.x > r.x + r.w + 35 ||
        lastPoint.y < r.y - 45 || lastPoint.y > r.y + r.h + 45) { note("released outside dock", dragApp, lastPoint); return; }
    id (*current)(void) = duo("DDDockApps");
    if (!current) { note("DDDockApps missing", NULL, lastPoint); return; }
    id apps = SEND(id)(current(), SELF_("mutableCopy"));
    SEND(void, id)(apps, SELF_("removeObject:"), dragApp);
    unsigned long n = SEND(unsigned long)(apps, SELF_("count"));
    double f = r.h > 0 ? (lastPoint.y - r.y) / r.h : 1;
    if (f < 0) f = 0;
    unsigned long i = (unsigned long)(f * (n + 1));
    if (i > n) i = n;
    if (n >= 5) {
        if (i > 4) i = 4;
        SEND(void, unsigned long, id)(apps, SELF_("replaceObjectAtIndex:withObject:"), i, dragApp);
    } else SEND(void, id, unsigned long)(apps, SELF_("insertObject:atIndex:"), dragApp, i);
    CFPreferencesSetAppValue(CFSTR_("apps"), apps, CFSTR_("com.duodock.prefs"));
    CFPreferencesAppSynchronize(CFSTR_("com.duodock.prefs"));
    objc_release(apps);
    SEND(void)(overlay, SELF_("placeDock"));
    note("added", dragApp, lastPoint);
}
static void finish(bool doDrop) {
    if (!dragWindow) return;
    if (doDrop) drop();
    void (*dragging)(bool) = duo("DDOverlayDragging");
    if (dragging) dragging(false);
    objc_release(dragApp);
    objc_release(dragWindow);
    dragApp = dragWindow = NULL;
}
static struct { Class c; IMP begin, move, willEnd, didEnd; } seen[8];
static int count;
static int slot(id self) {
    for (Class k = object_getClass(self); k; k = class_getSuperclass(k))
        for (int i = 0; i < count; i++) if (seen[i].c == k) return i;
    return -1;
}
static void hBegin(id self, SEL cmd, id interaction, id session) {
    int s = slot(self);
    if (s >= 0 && seen[s].begin) ((void (*)(id, SEL, id, id))seen[s].begin)(self, cmd, interaction, session);
    finish(false);
    id view = SEND(id)(interaction, SELF_("view"));
    id v = view, icon = NULL;
    while (v && !responds(v, "icon")) v = SEND(id)(v, SELF_("superview"));
    if (v) icon = SEND(id)(v, SELF_("icon"));
    id app = responds(icon, "applicationBundleID") ? SEND(id)(icon, SELF_("applicationBundleID")) : NULL;
    id window = view ? SEND(id)(view, SELF_("window")) : NULL;
    Point zero = {0, 0};
    note("drag began", app ? app : view, zero);
    if (!app || !window) return;
    dragApp = objc_retain(app);
    dragWindow = objc_retain(window);
    moved = false;
    track(session);
    void (*dragging)(bool) = duo("DDOverlayDragging");
    if (dragging) dragging(true);
}
static void hMove(id self, SEL cmd, id interaction, id session) {
    int s = slot(self);
    if (s >= 0 && seen[s].move) ((void (*)(id, SEL, id, id))seen[s].move)(self, cmd, interaction, session);
    moved = true;
    track(session);
}
static void end(id session) {
    if (!dragWindow) return;
    if (!moved) track(session);
    finish(true);
}
static void hWillEnd(id self, SEL cmd, id interaction, id session, unsigned long op) {
    end(session);
    int s = slot(self);
    if (s >= 0 && seen[s].willEnd) ((void (*)(id, SEL, id, id, unsigned long))seen[s].willEnd)(self, cmd, interaction, session, op);
}
static void hDidEnd(id self, SEL cmd, id interaction, id session, unsigned long op) {
    end(session);
    int s = slot(self);
    if (s >= 0 && seen[s].didEnd) ((void (*)(id, SEL, id, id, unsigned long))seen[s].didEnd)(self, cmd, interaction, session, op);
}

static void watch(Class k) {
    if (!k || count >= 8) return;
    for (Class s = k; s; s = class_getSuperclass(s))
        for (int i = 0; i < count; i++) if (seen[i].c == s) return;
    int i = count++;
    seen[i].c = k;
    seen[i].begin = hook(k, "dragInteraction:sessionWillBegin:", hBegin, "v32@0:8@16@24");
    seen[i].move = hook(k, "dragInteraction:sessionDidMove:", hMove, "v32@0:8@16@24");
    seen[i].willEnd = hook(k, "dragInteraction:session:willEndWithOperation:", hWillEnd, "v40@0:8@16@24Q32");
    seen[i].didEnd = hook(k, "dragInteraction:session:didEndWithOperation:", hDidEnd, "v40@0:8@16@24Q32");
}
static IMP oInit, oPlace, oDockMoved;
/* learn which class iOS really uses as the drag delegate */
static id hInit(id self, SEL cmd, id delegate) {
    if (delegate) { Point z = {0, 0}; note("drag delegate", (id)object_getClass(delegate), z); watch(object_getClass(delegate)); }
    return ((id (*)(id, SEL, id))oInit)(self, cmd, delegate);
}
static void hPlace(id self, SEL cmd) {
    overlay = self;
    ((void (*)(id, SEL))oPlace)(self, cmd);
}
static void hDockMoved(id self, SEL cmd) {
    dockView = self;
    if (oDockMoved) ((void (*)(id, SEL))oDockMoved)(self, cmd);
}

static IMP oMessage, oBanner;
static void setIcon(id view, id icon) {
    if (SEND(bool, Class)(view, SELF_("isKindOfClass:"), objc_getClass("UIImageView"))) {
        SEND(void, id)(view, SELF_("setImage:"), icon);
        SEND(void, long)(view, SELF_("setContentMode:"), 1);
        return;
    }
    id subs = SEND(id)(view, SELF_("subviews"));
    unsigned long n = SEND(unsigned long)(subs, SELF_("count"));
    for (unsigned long i = 0; i < n; i++) setIcon(SEND(id, unsigned long)(subs, SELF_("objectAtIndex:"), i), icon);
}
static void findIsland(id view, id icon) {
    if (object_getClass(view) == objc_getClass("DDIslandView")) { setIcon(view, icon); return; }
    id subs = SEND(id)(view, SELF_("subviews"));
    unsigned long n = SEND(unsigned long)(subs, SELF_("count"));
    for (unsigned long i = 0; i < n; i++) findIsland(SEND(id, unsigned long)(subs, SELF_("objectAtIndex:"), i), icon);
}
/* island message: swap the generic symbol for the sending app's icon */
static void hMessage(id self, SEL cmd, id title, id body, id bundle) {
    ((void (*)(id, SEL, id, id, id))oMessage)(self, cmd, title, body, bundle);
    Class img = objc_getClass("UIImage");
    if (!bundle || !responds((id)img, "_applicationIconImageForBundleIdentifier:format:scale:")) return;
    id icon = SEND(id, id, int, double)((id)img, SELF_("_applicationIconImageForBundleIdentifier:format:scale:"), bundle, 2, 2.0);
    if (icon) findIsland(SEND(id)(self, SELF_("view")), icon);
}
/* no stock banner for messaging apps while the island handles them */
static bool hBanner(id self, SEL cmd, id request) {
    static const char *apps[] = { "com.apple.MobileSMS", "net.whatsapp.WhatsApp", "ph.telegra.Telegraph",
        "com.facebook.Messenger", "com.hammerandchisel.discord", "org.whispersystems.signal",
        "com.toyopagroup.picaboo", "com.burbn.instagram" };
    id section = responds(request, "sectionIdentifier") ? SEND(id)(request, SELF_("sectionIdentifier")) : NULL;
    if (section && overlay && pref("island", 1))
        for (int i = 0; i < 8; i++)
            if (SEND(bool, id)(section, SELF_("isEqualToString:"), str(apps[i]))) return false;
    return oBanner ? ((bool (*)(id, SEL, id))oBanner)(self, cmd, request) : true;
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
    Class o = objc_getClass("DDOverlay"), d = objc_getClass("DDDockView");
    if (o) oPlace = hook(o, "placeDock", hPlace, "v16@0:8");
    if (d) oDockMoved = hook(d, "layoutSubviews", hDockMoved, "v16@0:8");
    Class ui = objc_getClass("UIDragInteraction");
    if (ui) oInit = hook(ui, "initWithDelegate:", hInit, "@24@0:8@16");
    if (o) oMessage = hook(o, "message:body:bundle:", hMessage, "v40@0:8@16@24@32");
    Class banner = objc_getClass("SBNotificationBannerDestination");
    if (banner) oBanner = hook(banner, "canReceiveNotificationRequest:", hBanner, "B24@0:8@16");
    watch(objc_getClass("SBIconView"));
}
