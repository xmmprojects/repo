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
__attribute__((constructor)) static void start(void) {
    dlopen("/System/Library/PrivateFrameworks/SpringBoardHome.framework/SpringBoardHome", 0x2);
    Class c = objc_getClass("SBIconView");
    if (!c) return;
    oBegin = hook(c, "dragInteraction:sessionWillBegin:", hBegin, "v32@0:8@16@24");
    oMove = hook(c, "dragInteraction:sessionDidMove:", hMove, "v32@0:8@16@24");
    oWillEnd = hook(c, "dragInteraction:session:willEndWithOperation:", hWillEnd, "v40@0:8@16@24Q32");
    oDidEnd = hook(c, "dragInteraction:session:didEndWithOperation:", hDidEnd, "v40@0:8@16@24Q32");
}
