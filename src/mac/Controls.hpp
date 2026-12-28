#pragma once
#import <Cocoa/Cocoa.h>
#include "icons.hpp"
#include "theme.hpp"
#include <algorithm>
#include <cmath>
#include <map>
using namespace aurora;
static NSString *ns(const string &s) {
    return [[NSString alloc] initWithBytes:s.data() length:s.size() encoding:NSUTF8StringEncoding]
               ?: @"";
}
static string utf(NSString *s) {
    return s ? string(s.UTF8String) : "";
}
static NSString *value(const Json &o, const char *k) {
    return ns(o.value(k, ""));
}
static NSColor *rgb(const string &hex) {
    auto color = strtoul(hex.c_str() + (hex[0] == '#'), nullptr, 16);
    return [NSColor colorWithSRGBRed:((color >> 16) & 255) / 255.
                               green:((color >> 8) & 255) / 255.
                                blue:(color & 255) / 255.
                               alpha:1];
}
static NSColor *mix(NSColor *a, NSColor *b, double fraction) {
    return [a blendedColorWithFraction:fraction ofColor:b] ?: a;
}
struct Paint {
    NSColor *bg, *fg, *accent, *panel, *line, *tint, *soft, *muted;
    bool aurora, dark;
    void set(int id) {
        id = std::clamp(id, 0, 19);
        auto &c = themes[id];
        dark = id >= 10;
        aurora = id == 0 || id == 10;
        bg = rgb(c.bg);
        fg = rgb(c.fg);
        accent = rgb(c.accent);
        panel = aurora ? rgb(dark ? "101a30" : "f2f8ff") : mix(bg, fg, 0.04);
        line = mix(bg, fg, .125);
        tint = mix(bg, accent, dark ? .23 : .14);
        soft = mix(bg, fg, dark ? .08 : .035);
        muted = mix(bg, fg, .67);
        if (aurora) {
            tint = rgb(dark ? "124345" : "cbf6f0");
            soft = rgb(dark ? "151f34" : "f3f7fc");
            muted = rgb(dark ? "b0bfd6" : "52607a");
        }
    }
};
static NSFont *sys(double pt, NSFontWeight weight = NSFontWeightRegular) {
    return [NSFont systemFontOfSize:pt weight:weight];
}
static void fillShape(NSRect r, NSColor *c, double radius = 0) {
    [c setFill];
    [[NSBezierPath bezierPathWithRoundedRect:r xRadius:radius yRadius:radius] fill];
}
static void strokeShape(NSRect r, NSColor *c, double radius = 0) {
    [c setStroke];
    [[NSBezierPath bezierPathWithRoundedRect:NSInsetRect(r, .5, .5) xRadius:radius
                                     yRadius:radius] stroke];
}
static void icon(NSString *name, NSRect rect, NSColor *color) {
    if (!name.length)
        return;
    if ([name isEqualToString:@"App"]) {
        [[NSImage imageNamed:@"sidebar"] drawInRect:rect
                                           fromRect:NSZeroRect
                                          operation:NSCompositingOperationSourceOver
                                           fraction:1
                                     respectFlipped:YES
                                              hints:nil];
        return;
    }
    auto &paths = iconPaths(utf(name));
    NSBezierPath *p = [NSBezierPath bezierPath];
    p.lineWidth = 1.75 * rect.size.width / 24;
    p.lineCapStyle = NSLineCapStyleRound;
    p.lineJoinStyle = NSLineJoinStyleRound;
    for (auto &points : paths) {
        bool first = true;
        for (auto pt : points) {
            NSPoint point = NSMakePoint(rect.origin.x + pt.x * rect.size.width / 24,
                                        rect.origin.y + pt.y * rect.size.height / 24);
            if (first)
                [p moveToPoint:point];
            else
                [p lineToPoint:point];
            first = false;
        }
    }
    [color setStroke];
    [p stroke];
}
static void label(NSString *text, NSRect r, NSFont *font, NSColor *c,
                  NSTextAlignment align = NSTextAlignmentLeft) {
    if (!text.length || r.size.width < 1)
        return;
    NSMutableParagraphStyle *s = [NSMutableParagraphStyle new];
    s.lineBreakMode = NSLineBreakByTruncatingTail;
    s.alignment = align;
    CGFloat h = ceil(font.ascender - font.descender + font.leading);
    r.origin.y += floor((r.size.height - h) / 2);
    r.size.height = h + 2;
    [text drawInRect:r
        withAttributes:@{
            NSFontAttributeName : font,
            NSForegroundColorAttributeName : c,
            NSParagraphStyleAttributeName : s
        }];
}
static NSRect rect(double x, double y, double w, double h) {
    return NSMakeRect(round(x), round(y), std::max(0., round(w)), std::max(0., round(h)));
}
@interface Surface : NSView
@property NSColor *fill, *glow, *edge;
@property CGFloat radius;
@property BOOL side;
@end
@implementation Surface
- (BOOL)isFlipped {
    return YES;
}
- (void)drawRect:(NSRect)dirty {
    if (_fill)
        fillShape(self.bounds, _fill, _radius);
    if (_glow) {
        auto b = self.bounds;
        if (_side) {
            b.origin.y += b.size.height * .47;
            b.size.height *= .53;
            NSGradient *g = [[NSGradient alloc] initWithColors:@[
                [_glow colorWithAlphaComponent:0], [_glow colorWithAlphaComponent:.05],
                [_glow colorWithAlphaComponent:.35], [rgb("886aff") colorWithAlphaComponent:.29],
                [_glow colorWithAlphaComponent:.06]
            ]];
            [g drawInRect:b angle:90];
            // Two translucent bands behind the original sidebar mark.
            for (int i = 0; i < 2; i++) {
                auto v = [NSBezierPath bezierPath];
                double y = NSMaxY(b) - 65 + i * 47;
                [v moveToPoint:NSMakePoint(0, y)];
                [v lineToPoint:NSMakePoint(NSWidth(b), y - 115)];
                [v lineToPoint:NSMakePoint(NSWidth(b), y - 60)];
                [v lineToPoint:NSMakePoint(0, y + 40)];
                [v closePath];
                [[_glow colorWithAlphaComponent:i ? .17 : .25] setFill];
                [v fill];
            }
        } else {
            NSGradient *g = [[NSGradient alloc] initWithColors:@[
                [rgb("abbfff") colorWithAlphaComponent:.09], [_glow colorWithAlphaComponent:0],
                [rgb("a1b2ff") colorWithAlphaComponent:.23], [_glow colorWithAlphaComponent:.26],
                [_glow colorWithAlphaComponent:0], [_glow colorWithAlphaComponent:0]
            ]];
            [g drawInRect:b angle:65];
        }
    }
    if (_edge)
        strokeShape(self.bounds, _edge, _radius);
}
@end
@interface Tool : NSButton
@property NSString *op, *arg, *symbol, *shortcut, *subtitle;
@property NSColor *ink, *fill, *edge, *hoverColor, *dot, *gradient;
@property BOOL alignLeft, alignRight;
@property (nonatomic) BOOL hovered;
@property CGFloat radius, iconSize, leadingInset;
@property NSString *disclosure;
@property (copy) NSMenu * (^menuProvider)(NSString *);
@property (weak) Tool *accessory, *ownerRow;
@property NSTrackingArea *tracking;
@end
@implementation Tool
- (BOOL)isFlipped {
    return YES;
}
- (BOOL)acceptsFirstResponder {
    return NO;
}
- (NSMenu *)menuForEvent:(NSEvent *)event {
    return _menuProvider ? _menuProvider(_arg) : [super menuForEvent:event];
}
- (void)updateTrackingAreas {
    [super updateTrackingAreas];
    if (_tracking)
        [self removeTrackingArea:_tracking];
    _tracking =
        [[NSTrackingArea alloc] initWithRect:NSZeroRect
                                     options:NSTrackingActiveInKeyWindow |
                                             NSTrackingMouseEnteredAndExited | NSTrackingInVisibleRect
                                       owner:self
                                    userInfo:nil];
    [self addTrackingArea:_tracking];
}
- (void)mouseEntered:(NSEvent *)e {
    self.hovered = YES;
}
- (void)mouseExited:(NSEvent *)e {
    self.hovered = NO;
}
- (void)setHovered:(BOOL)hovered {
    _hovered = hovered;
    self.needsDisplay = YES;
    _accessory.needsDisplay = YES;
    _ownerRow.needsDisplay = YES;
}
- (BOOL)showsAccessory {
    return _fill || _hovered || self.highlighted || _accessory.hovered || _accessory.highlighted;
}
- (void)drawRect:(NSRect)r {
    if (_ownerRow && !_ownerRow.showsAccessory)
        return;
    auto b = self.bounds;
    auto w = NSWidth(b), h = NSHeight(b);
    auto c = !self.enabled ? [_ink colorWithAlphaComponent:.38] : _ink;
    if (_fill)
        fillShape(b, _fill, _radius);
    if (_gradient)
        [[[NSGradient alloc] initWithStartingColor:_fill endingColor:_gradient]
            drawInBezierPath:[NSBezierPath bezierPathWithRoundedRect:b xRadius:_radius yRadius:_radius]
                       angle:20];
    if (_edge)
        strokeShape(b, _edge, _radius);
    if (self.enabled && _hoverColor && (_hovered || self.highlighted || _accessory.hovered))
        fillShape(b, _hoverColor, _radius);
    double side = _iconSize ?: 18;
    if (_accessory && self.showsAccessory)
        w -= NSWidth(_accessory.frame);
    double x = _alignLeft ? (_leadingInset ?: 11) : (_symbol.length ? (w - side) / 2 : 0);
    if (_disclosure.length)
        icon(_disclosure, rect(x - 21, (h - 14) / 2, 14, 14), c);
    if (_dot) {
        fillShape(rect(x + 3, h / 2 - 4, 9, 9), _dot, 4.5);
        x += 25;
    }
    if (_symbol.length) {
        icon(_symbol, rect(x, (h - side) / 2, side, side), c);
        x += side + 8;
    }
    CGFloat k = _shortcut.length
                    ? [_shortcut sizeWithAttributes:@{NSFontAttributeName : sys(12)}].width + 16
                    : 0;
    if (_subtitle.length)
        label(_subtitle, rect(x, h / 2, w - x - 9, 20), sys(12), [c colorWithAlphaComponent:.67]);
    label(self.title, rect(x, 0, w - x - (_alignLeft ? 8 : 0) - k, _subtitle.length ? h - 20 : h),
          self.font, c,
          _alignLeft    ? NSTextAlignmentLeft
          : _alignRight ? NSTextAlignmentRight
                        : NSTextAlignmentCenter);
    if (k)
        label(_shortcut, rect(w - k - 8, 0, k, _subtitle.length ? h - 20 : h), sys(12),
              [c colorWithAlphaComponent:.72], NSTextAlignmentRight);
}
@end
// Keep AppKit's menu tracking, placement and dismissal. Draw the item using
// the editor palette instead of the system-wide selection color.
@interface RowMenuButton : NSButton
@property NSString *symbol;
@property NSColor *ink, *activeInk, *tint;
@property BOOL hovered;
@end
@implementation RowMenuButton
- (BOOL)isFlipped {
    return YES;
}
- (BOOL)acceptsFirstMouse:(NSEvent *)event {
    return YES;
}
- (void)viewDidMoveToWindow {
    [super viewDidMoveToWindow];
    _hovered = NO;
}
- (void)mouseEntered:(NSEvent *)event {
    _hovered = YES;
    self.needsDisplay = YES;
}
- (void)mouseExited:(NSEvent *)event {
    _hovered = NO;
    self.needsDisplay = YES;
}
- (void)drawRect:(NSRect)dirty {
    auto item = self.enclosingMenuItem;
    BOOL active = self.highlighted || item.highlighted || (_hovered && !item.menu.highlightedItem);
    if (active)
        fillShape(NSInsetRect(self.bounds, 5, 1), _tint, 6);
    NSColor *ink = active ? _activeInk : _ink;
    icon(_symbol, rect(14, 7, 16, 16), ink);
    label(self.title, rect(37, 0, NSWidth(self.bounds) - 49, 30), self.font, ink);
}
- (void)activateItem:(id)sender {
    NSMenuItem *item = self.enclosingMenuItem;
    NSMenu *menu = item.menu;
    if (!menu || !item.enabled)
        return;
    NSInteger index = [menu indexOfItem:item];
    if (index < 0)
        return;
    [menu cancelTrackingWithoutAnimation];
    [menu performActionForItemAtIndex:index];
}
- (void)keyDown:(NSEvent *)event {
    if (event.keyCode == 36 || event.keyCode == 76 || event.keyCode == 49)
        [self activateItem:nil];
    else
        [super keyDown:event];
}
@end
// Keep a local drag within this shelf. No filenames, paths or note data
// need to be published on the drag pasteboard.
static NSPasteboardType const workspaceNoteType = @"app.auroramarkdown.workspace-note";
@interface WorkspaceNote : Tool <NSDraggingSource>
@end
@implementation WorkspaceNote
- (NSDragOperation)draggingSession:(NSDraggingSession *)session
    sourceOperationMaskForDraggingContext:(NSDraggingContext)context {
    return context == NSDraggingContextWithinApplication ? NSDragOperationMove : NSDragOperationNone;
}
- (void)mouseDown:(NSEvent *)event {
    if (!self.enabled || (event.modifierFlags & NSEventModifierFlagControl)) {
        [super mouseDown:event];
        return;
    }
    // Delay opening the note until mouse-up. Dragging a different row must
    // leave the active document and its editor selection alone.
    const NSPoint start = event.locationInWindow;
    while (self.window) {
        auto next =
            [self.window nextEventMatchingMask:NSEventMaskLeftMouseDragged | NSEventMaskLeftMouseUp
                                     untilDate:NSDate.distantFuture
                                        inMode:NSEventTrackingRunLoopMode
                                       dequeue:YES];
        if (!next)
            return;
        NSPoint p = next.locationInWindow;
        if (next.type == NSEventTypeLeftMouseUp) {
            if (NSPointInRect([self convertPoint:p fromView:nil], self.bounds))
                [self sendAction:self.action to:self.target];
            return;
        }
        if (std::hypot(p.x - start.x, p.y - start.y) < 4)
            continue;
        auto writer = [NSPasteboardItem new];
        [writer setString:@"move" forType:workspaceNoteType];
        auto drag = [[NSDraggingItem alloc] initWithPasteboardWriter:writer];
        auto image =
            [NSImage imageWithSize:self.bounds.size
                           flipped:YES
                    drawingHandler:^BOOL(NSRect r) {
                        fillShape(r, NSColor.controlBackgroundColor, 7);
                        icon(@"FileText", rect(10, 8, 16, 16), NSColor.labelColor);
                        label(self.title, rect(34, 0, NSWidth(r) - 42, 32), sys(14), NSColor.labelColor);
                        return YES;
                    }];
        [drag setDraggingFrame:self.bounds contents:image];
        [self beginDraggingSessionWithItems:@[ drag ] event:next source:self];
        return;
    }
}
@end

@interface WorkspaceShelf : Surface <NSDraggingDestination>
@property (copy) BOOL (^moveNote)(NSString *, NSString *);
@property NSColor *accent;
@property (weak) Tool *dropRow;
@property NSTimeInterval lastScroll;
@end
@implementation WorkspaceShelf
- (Tool *)folderAtPoint:(NSPoint)p {
    if (!NSPointInRect(p, self.visibleRect))
        return nil;
    for (Tool *row in self.subviews) {
        if ([row isKindOfClass:Tool.class] && NSMinY(row.frame) <= p.y && p.y < NSMaxY(row.frame) &&
            ([row.op isEqual:@"tree"] || [row.op isEqual:@"workspaceCollapsed"]))
            return row;
    }
    return nil;
}
- (void)highlightFolder:(Tool *)row {
    if (_dropRow == row)
        return;
    _dropRow.fill = _dropRow.edge = nil;
    _dropRow.needsDisplay = YES;
    _dropRow = row;
    row.fill = [_accent colorWithAlphaComponent:.16];
    row.edge = _accent;
    row.needsDisplay = YES;
}
- (BOOL)wantsPeriodicDraggingUpdates {
    return YES;
}
- (NSDragOperation)draggingEntered:(id<NSDraggingInfo>)sender {
    return [self draggingUpdated:sender];
}
- (NSDragOperation)draggingUpdated:(id<NSDraggingInfo>)sender {
    auto source = (WorkspaceNote *)sender.draggingSource;
    if (![source isKindOfClass:WorkspaceNote.class] || source.superview != self)
        return NSDragOperationNone;
    NSPoint p = [self convertPoint:sender.draggingLocation fromView:nil];
    auto visible = self.visibleRect;
    auto now = NSProcessInfo.processInfo.systemUptime;
    if (now - _lastScroll > .04) {
        double step = p.y < NSMinY(visible) + 16 ? -12 : p.y >= NSMaxY(visible) - 16 ? 12 : 0;
        if (step) {
            [self scrollPoint:NSMakePoint(0, NSMinY(visible) + step)];
            p = [self convertPoint:sender.draggingLocation fromView:nil];
            _lastScroll = now;
        }
    }
    [self highlightFolder:[self folderAtPoint:p]];
    return _dropRow ? NSDragOperationMove : NSDragOperationNone;
}
- (void)draggingExited:(id<NSDraggingInfo>)sender {
    [self highlightFolder:nil];
}
- (void)draggingEnded:(id<NSDraggingInfo>)sender {
    [self highlightFolder:nil];
}
- (BOOL)performDragOperation:(id<NSDraggingInfo>)sender {
    return [self dropNote:sender.draggingSource
                  atPoint:[self convertPoint:sender.draggingLocation fromView:nil]];
}
- (BOOL)dropNote:(Tool *)source atPoint:(NSPoint)location {
    auto row = [self folderAtPoint:location];
    [self highlightFolder:nil];
    return row && [source isKindOfClass:WorkspaceNote.class] && source.superview == self && _moveNote &&
           _moveNote(source.arg, row.arg);
}
@end

static Surface *box(NSView *v, NSRect r, NSColor *fill) {
    Surface *b = [[Surface alloc] initWithFrame:r];
    b.fill = fill;
    [v addSubview:b];
    return b;
}
static NSScrollView *scrollView(NSView *parent, NSView *content) {
    NSScrollView *sc = [[NSScrollView alloc] initWithFrame:parent.bounds];
    sc.hasVerticalScroller = YES;
    sc.autohidesScrollers = YES;
    sc.drawsBackground = NO;
    sc.scrollerStyle = NSScrollerStyleOverlay;
    sc.documentView = content;
    [parent addSubview:sc];
    return sc;
}
@interface SplitGrip : NSView
@property (copy) void (^move)(CGFloat);
@end
@implementation SplitGrip
- (void)resetCursorRects {
    [self addCursorRect:self.bounds cursor:NSCursor.resizeLeftRightCursor];
}
- (void)mouseDragged:(NSEvent *)e {
    _move(e.locationInWindow.x);
}
- (void)mouseDown:(NSEvent *)e {
    if (e.clickCount == 2)
        _move(-1);
}
@end
@interface NoteView : NSTextView
@property (copy) void (^hit)(NSUInteger);
@property (copy) void (^willHit)(void);
@property (copy) BOOL (^imagePaste)(NSData *);
@property (copy) void (^drop)(NSArray<NSURL *> *);
@property (copy) void (^escape)(void);

@property NSMutableArray<NSValue *> *codeFrames;
@property NSColor *codeFill, *codeLine;
@end
@implementation NoteView
- (void)drawViewBackgroundInRect:(NSRect)r {
    [super drawViewBackgroundInRect:r];
    for (NSValue *v in _codeFrames)
        if (NSIntersectsRect(v.rectValue, r)) {
            fillShape(v.rectValue, _codeFill, 9);
            strokeShape(v.rectValue, _codeLine, 9);
        }
}
- (void)mouseDown:(NSEvent *)e {
    if (!_hit || e.clickCount > 1) {
        [super mouseDown:e];
        return;
    }
    if (_willHit)
        _willHit();
    auto p = [self convertPoint:e.locationInWindow fromView:nil];
    auto i = [self characterIndexForInsertionAtPoint:p];
    if (i < self.string.length && [self.textStorage attribute:NSLinkAttributeName
                                                      atIndex:i
                                               effectiveRange:nil]) {
        [super mouseDown:e];
        return;
    }
    [super mouseDown:e];
    if (self.selectedRange.length == 0 && _hit)
        _hit(i);
}
- (void)keyDown:(NSEvent *)e {
    if (!self.hasMarkedText && _escape &&
        (e.keyCode == 53 || (e.keyCode == 36 && (e.modifierFlags & NSEventModifierFlagCommand)))) {
        _escape();
        return;
    }
    [super keyDown:e];
}
- (void)paste:(id)sender {
    NSPasteboard *pb = NSPasteboard.generalPasteboard;
    if (_imagePaste) {
        NSData *data = [pb dataForType:NSPasteboardTypePNG];
        if (!data && [pb dataForType:NSPasteboardTypeTIFF]) {
            auto bmp = [NSBitmapImageRep imageRepWithData:[pb dataForType:NSPasteboardTypeTIFF]];
            data = [bmp representationUsingType:NSBitmapImageFileTypePNG properties:@{}];
        }
        if (data && _imagePaste(data))
            return;
    }
    if (self.editable)
        [super pasteAsPlainText:sender];
}
- (BOOL)validateMenuItem:(NSMenuItem *)item {
    if (item.action == @selector(paste:) && !self.editable && _imagePaste) {
        return [NSPasteboard.generalPasteboard
                   availableTypeFromArray:@[ NSPasteboardTypePNG, NSPasteboardTypeTIFF ]] != nil;
    }
    return [super validateMenuItem:item];
}
- (NSDragOperation)draggingEntered:(id<NSDraggingInfo>)sender {
    if (_drop && [sender.draggingPasteboard availableTypeFromArray:@[ NSPasteboardTypeFileURL ]])
        return NSDragOperationCopy;
    return [super draggingEntered:sender];
}
- (BOOL)performDragOperation:(id<NSDraggingInfo>)sender {
    NSArray *urls = [sender.draggingPasteboard
        readObjectsForClasses:@[ NSURL.class ]
                      options:@{NSPasteboardURLReadingFileURLsOnlyKey : @YES}];
    if (_drop && urls.count) {
        _drop(urls);
        return YES;
    }
    return [super performDragOperation:sender];
}
@end
static NoteView *makeText(BOOL edit) {
    NoteView *v = [[NoteView alloc] initWithFrame:rect(0, 0, 600, 500)];
    v.richText = !edit;
    v.editable = edit;
    v.selectable = YES;
    v.allowsUndo = NO;
    v.drawsBackground = NO;
    v.textContainer.widthTracksTextView = YES;
    v.textContainer.lineFragmentPadding = 0;
    v.minSize = NSMakeSize(0, 1);
    v.maxSize = NSMakeSize(CGFLOAT_MAX, CGFLOAT_MAX);
    v.verticallyResizable = YES;
    v.horizontallyResizable = NO;
    v.autoresizingMask = NSViewWidthSizable;
    v.automaticDashSubstitutionEnabled = NO;
    v.automaticQuoteSubstitutionEnabled = NO;
    v.automaticTextReplacementEnabled = NO;
    v.automaticLinkDetectionEnabled = NO;
    v.automaticSpellingCorrectionEnabled = NO;
    [v registerForDraggedTypes:@[ NSPasteboardTypeFileURL, NSPasteboardTypeString ]];
    return v;
}
@interface PalettePanel : NSPanel
@end
@implementation PalettePanel
- (BOOL)canBecomeKeyWindow {
    return YES;
}
- (void)cancelOperation:(id)sender {
    [NSApp abortModal];
}
@end
