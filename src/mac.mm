#include "editor.hpp"
#include "chart.hpp"
#include "formats.hpp"
#include "markdown.hpp"
#include "mac/Controls.hpp"
#import <PDFKit/PDFKit.h>
#import <Vision/Vision.h>
#import <Speech/Speech.h>
#import <UniformTypeIdentifiers/UniformTypeIdentifiers.h>
#import <CoreText/CoreText.h>
#include <set>
#include <memory>
static string localeTag() {
    return utf(NSLocale.preferredLanguages.firstObject);
}
static void moveToTrash(const Path &path) {
    NSURL *url = [NSURL fileURLWithPath:ns(path.u8string()) isDirectory:NO];
    if (![NSFileManager.defaultManager trashItemAtURL:url resultingItemURL:nil error:nil])
        throw std::runtime_error("trash");
}
static Path pick(const string &action, const Path &name) {
    if (action == "saveAs" || action == "export") {
        NSSavePanel *p = [NSSavePanel savePanel];
        p.nameFieldStringValue = ns(name.filename().u8string());
        if (name.has_parent_path())
            p.directoryURL = [NSURL fileURLWithPath:ns(name.parent_path().u8string()) isDirectory:YES];
        p.canCreateDirectories = YES;
        if ([p runModal] == NSModalResponseOK)
            return p.URL.fileSystemRepresentation;
        return {};
    }
    NSOpenPanel *p = NSOpenPanel.openPanel;
    p.canChooseDirectories = action == "folder";
    p.canChooseFiles = !p.canChooseDirectories;
    if (action == "font") {
        NSMutableArray *types = [NSMutableArray array];
        for (NSString *ext in @[ @"ttf", @"otf", @"ttc", @"woff", @"woff2" ]) {
            UTType *type = [UTType typeWithFilenameExtension:ext];
            if (type)
                [types addObject:type];
        }
        p.allowedContentTypes = types;
    } else if (action == "recover")
        p.allowedContentTypes = @[ UTTypeJSON ];
    else if (action == "ocr")
        p.allowedContentTypes = @[ UTTypeImage ];
    else if (action == "speech")
        p.allowedContentTypes = @[ UTTypeAudio ];
    else if (action == "legacy")
        p.allowedContentTypes = @[ UTTypeRTF, [UTType typeWithFilenameExtension:@"doc"] ];
    else if (action == "open")
        p.allowedContentTypes = @[
            UTTypePlainText, [UTType typeWithFilenameExtension:@"md"],
            [UTType typeWithFilenameExtension:@"mdown"], [UTType typeWithFilenameExtension:@"mdx"]
        ];
    if ([p runModal] == NSModalResponseOK)
        return p.URL.fileSystemRepresentation;
    return {};
}

static Selection bytes(NSString *s, NSRange r, size_t offset = 0) {
    NSUInteger a = MIN(s.length, r.location), z = MIN(s.length, NSMaxRange(r));
    return {offset + [[s substringToIndex:a] lengthOfBytesUsingEncoding:NSUTF8StringEncoding],
            offset + [[s substringToIndex:z] lengthOfBytesUsingEncoding:NSUTF8StringEncoding]};
}
static NSRange chars(const string &s, Selection r, size_t off = 0) {
    auto count = [&](size_t n) { return ns(s.substr(off, n > off ? n - off : 0)).length; };
    auto a = count(r.start), z = count(r.end);
    return NSMakeRange(a, z > a ? z - a : 0);
}
static NSString *leaf(const Json &doc) {
    return value(doc, "path").lastPathComponent;
}
static NSString *dateString(double t) {
    NSDate *d = [NSDate dateWithTimeIntervalSince1970:t / 1000.];
    return [NSDateFormatter localizedStringFromDate:d
                                          dateStyle:NSDateFormatterShortStyle
                                          timeStyle:NSDateFormatterShortStyle];
}
static NSString *registerFace(const string &data) {
    NSData *d = [NSData dataWithBytes:data.data() length:data.size()];
    NSArray *fonts =
        CFBridgingRelease(CTFontManagerCreateFontDescriptorsFromData((__bridge CFDataRef)d));
    if (!fonts.count)
        return nil;
    CTFontManagerRegisterFontDescriptors((__bridge CFArrayRef)fonts, kCTFontManagerScopeProcess, true,
                                         nil);
    return CFBridgingRelease(CTFontDescriptorCopyAttribute(
        (__bridge CTFontDescriptorRef)fonts.firstObject, kCTFontFamilyNameAttribute));
}
@interface AuroraDelegate
    : NSObject <NSApplicationDelegate, NSWindowDelegate, NSTextViewDelegate, NSSearchFieldDelegate> {
    std::unique_ptr<Library> library;
    std::unique_ptr<Editor> ed;
    NSWindow *window;
    NSMutableArray<NSURL *> *pending;
    NSString *testSupport;
    NSTextField *noResults;
    bool expectStoreFailure;
    BOOL testing, zh, ready;
    SFSpeechRecognizer *recognizer;
    SFSpeechRecognitionTask *speechTask;

    Surface *root, *sidebar, *header, *toolbar, *status, *outline;
    WorkspaceShelf *shelf;
    Tool *pendingFolder;
    NSScrollView *libraryScroll, *sourceScroll, *reader, *outlineScroll;
    NSTextField *folderName;
    NoteView *source, *preview, *inlineText;
    SplitGrip *grip;
    Tool *undoButton, *redoButton, *saveButton, *details, *zoomLabel;
    Paint paint;
    enum Mode { Live, Split, Read } mode;
    bool collapsed, focus, typewriter, outlineOpen, syncing, changing, storageError, building;
    double splitRatio;
    std::vector<Block> blocks;
    std::vector<NSRange> ranges;
    Selection before, active;
    string editKind;
    bool editing;
    NSTimer *renderTimer, *persistTimer, *hideTimer;
    NSTextField *notice;
    NSCache<NSString *, NSImage *> *pictures;
    NSMutableDictionary<NSString *, NSString *> *fontAliases;
    NSPanel *panel;
    Surface *results;
    NSSearchField *query;
    NSMutableArray<Tool *> *choices;
    Tool *picked;
    NSString *dialogKind;
    NSInteger highlighted;
    NSMutableDictionary<NSString *, NSControl *> *settings;
    NSMutableDictionary<NSNumber *, NSScrollView *> *settingsPages;
    NSInteger settingsTab;
    NSTextView *snapshotText;
    NSPopUpButton *snapshotPicker;
    Tool *restoreButton;
    NSView *shade;
    NSMutableDictionary<NSString *, Tool *> *rowMenus;
}
- (void)act:(NSString *)command value:(NSString *)arg;
- (void)refresh;
- (void)render;
- (void)layout;
- (void)startBlock:(size_t)idx;
- (void)selfTest;
- (void)dialog:(NSString *)name;
- (void)endTest:(int)code;
- (void)openPending;
- (void)statusChanged;
- (void)execute:(NSString *)op value:(NSString *)arg;
- (void)feedback:(NSString *)message;
- (BOOL)moveNote:(NSString *)identifier toFolder:(NSString *)folder;
@end

#define T(c, e) (zh ? @c : @e)
@implementation AuroraDelegate
- (instancetype)init {
    if ((self = [super init])) {
        pending = [NSMutableArray array];
        pictures = [NSCache new];
        pictures.totalCostLimit = 64u << 20;
        fontAliases = [NSMutableDictionary dictionary];
        splitRatio = .5;
    }
    return self;
}
- (void)command:(NSMenuItem *)sender {
    if (panel.isVisible)
        return;
    if (folderName.currentEditor && [@[ @"undo", @"redo" ] containsObject:sender.representedObject]) {
        NSUndoManager *undo = folderName.currentEditor.undoManager;
        if ([sender.representedObject isEqual:@"undo"])
            [undo undo];
        else
            [undo redo];
        return;
    }
    [self act:sender.representedObject value:@""];
}
- (BOOL)confirmTrash:(const Path &)path {
    if (testing)
        return NO;
    NSAlert *alert = [NSAlert new];
    alert.alertStyle = NSAlertStyleWarning;
    alert.messageText = zh ? @"将源文件移到废纸篓？" : @"Move the original file to the Trash?";
    alert.informativeText = ns(path.u8string());
    [alert addButtonWithTitle:zh ? @"取消" : @"Cancel"];
    NSButton *move = [alert addButtonWithTitle:zh ? @"移到废纸篓" : @"Move to Trash"];
    move.hasDestructiveAction = YES;
    return [alert runModal] == NSAlertSecondButtonReturn;
}
- (void)setMenus:(BOOL)cn {
    zh = cn;
    NSMenu *bar = [[NSMenu alloc] init];
    auto menu = [&](NSString *title) {
        NSMenu *m = [[NSMenu alloc] initWithTitle:title];
        NSMenuItem *i = [bar addItemWithTitle:title action:nil keyEquivalent:@""];
        [bar setSubmenu:m forItem:i];
        return m;
    };
    auto add = [&](NSMenu *m, NSString *title, NSString *key, NSString *act) {
        NSMenuItem *item = [m addItemWithTitle:title action:@selector(command:) keyEquivalent:key];
        item.representedObject = act;
        item.target = self;
    };
    NSMenu *app = menu(@"AuroraMarkdown");
    [app addItemWithTitle:cn ? @"关于 AuroraMarkdown" : @"About AuroraMarkdown"
                   action:@selector(orderFrontStandardAboutPanel:)
            keyEquivalent:@""];
    add(app, cn ? @"设置…" : @"Settings…", @",", @"prefs");
    add(app, cn ? @"界面语言 / Language" : @"Language / 界面语言", @"", @"language");
    [app addItem:NSMenuItem.separatorItem];
    [app addItemWithTitle:cn ? @"隐藏 AuroraMarkdown" : @"Hide AuroraMarkdown"
                   action:@selector(hide:)
            keyEquivalent:@"h"];
    [app addItemWithTitle:cn ? @"退出 AuroraMarkdown" : @"Quit AuroraMarkdown"
                   action:@selector(terminate:)
            keyEquivalent:@"q"];
    NSMenu *file = menu(cn ? @"文件" : @"File");
    add(file, cn ? @"新建文档…" : @"New…", @"n", @"new");
    add(file, cn ? @"打开…" : @"Open…", @"o", @"open");
    add(file, cn ? @"打开文件夹…" : @"Open Folder…", @"", @"openFolder");
    add(file, cn ? @"最近打开" : @"Open Recent", @"O", @"recent");
    [file addItem:NSMenuItem.separatorItem];
    add(file, cn ? @"保存" : @"Save", @"s", @"save");
    add(file, cn ? @"另存为…" : @"Save As…", @"S", @"saveAs");
    add(file, cn ? @"格式转换…" : @"Convert…", @"", @"convert");
    add(file, cn ? @"本地备份…" : @"Local Backup…", @"", @"local");
    [file addItemWithTitle:cn ? @"关闭窗口" : @"Close"
                    action:@selector(performClose:)
             keyEquivalent:@"w"];
    NSMenu *edit = menu(cn ? @"编辑" : @"Edit");
    add(edit, cn ? @"撤销" : @"Undo", @"z", @"undo");
    add(edit, cn ? @"重做" : @"Redo", @"Z", @"redo");
    NSArray *texts =
        cn ? @[ @"剪切", @"复制", @"粘贴", @"全选" ] : @[ @"Cut", @"Copy", @"Paste", @"Select All" ];
    NSArray *acts = @[ @"cut:", @"copy:", @"paste:", @"selectAll:" ];
    NSArray *keys = @[ @"x", @"c", @"v", @"a" ];
    for (NSUInteger i = 0; i < acts.count; i++)
        [edit addItemWithTitle:texts[i] action:NSSelectorFromString(acts[i]) keyEquivalent:keys[i]];
    add(edit, cn ? @"全文搜索" : @"Search Files", @"F", @"search");
    NSMenu *view = menu(cn ? @"视图" : @"View");
    add(view, cn ? @"命令面板" : @"Command palette", @"k", @"commands");
    add(view, cn ? @"切换侧栏" : @"Toggle Sidebar", @"", @"aside");
    add(view, cn ? @"专注模式" : @"Focus Mode", @"", @"focus");
    add(view, cn ? @"大纲" : @"Outline", @"", @"outline");
    add(view, T("即时渲染", "Live"), @"1", @"live");
    add(view, T("分栏", "Split"), @"2", @"split");
    add(view, T("阅读", "Read"), @"3", @"read");
    add(view, T("侧栏", "Sidebar"), @"\\", @"aside");
    add(view, T("放大", "Zoom in"), @"=", @"plus");
    add(view, T("缩小", "Zoom out"), @"-", @"minus");
    add(view, T("实际大小", "Actual size"), @"0", @"reset");
    add(file, T("打印…", "Print…"), @"p", @"print");
    add(edit, T("粗体", "Bold"), @"b", @"bold");
    add(edit, T("斜体", "Italic"), @"i", @"italic");
    NSApp.mainMenu = bar;
}
- (void)applicationDidFinishLaunching:(NSNotification *)notification {
    testing = [NSProcessInfo.processInfo.arguments containsObject:@"--aurora-self-test"];
    NSString *support =
        [NSSearchPathForDirectoriesInDomains(NSApplicationSupportDirectory, NSUserDomainMask, YES)
                .firstObject stringByAppendingPathComponent:@"AuroraMarkdown"];
    if (testing)
        support = testSupport =
            [NSTemporaryDirectory() stringByAppendingPathComponent:NSUUID.UUID.UUIDString];
    __weak AuroraDelegate *owner = self;
    try {
        Trash trash{[owner](const Path &p) { return [owner confirmTrash:p] == YES; }, moveToTrash};
        library = std::make_unique<Library>(fs::u8path(utf(support)), pick, trash);
        ed = std::make_unique<Editor>(*library, testing ? "zh" : localeTag());
    } catch (...) {
        if (testing)
            exit(1);
        NSAlert *alert = [NSAlert new];
        alert.messageText = @"无法读取本地工作区 / Cannot read local workspace";
        alert.informativeText = support;
        [alert runModal];
        [NSApp terminate:nil];
        return;
    }
    if (ed->state.contains("typefaces"))
        for (auto &font : ed->state.at("typefaces")) {
            try {
                auto data = decode64(
                    library->execute({{"op", "readFont"}, {"key", font.at("key")}}, "").get<string>());
                NSString *name = registerFace(data);
                if (name)
                    fontAliases[value(font, "name")] = name;
            } catch (...) {
            }
        }
    NSRect screen = NSScreen.mainScreen.visibleFrame;
    NSRect frame = rect(0, 0, testing ? 1440 : MIN(1300, screen.size.width - 36),
                        testing ? 920 : MIN(850, screen.size.height - 70));
    window =
        [[NSWindow alloc] initWithContentRect:frame
                                    styleMask:NSWindowStyleMaskTitled | NSWindowStyleMaskResizable |
                                              NSWindowStyleMaskMiniaturizable | NSWindowStyleMaskClosable
                                      backing:NSBackingStoreBuffered
                                        defer:NO];
    window.minSize = NSMakeSize(790, 540);
    window.releasedWhenClosed = NO;
    window.delegate = self;
    root = [[Surface alloc] initWithFrame:frame];
    window.contentView = root;
    sidebar = box(root, NSZeroRect, nil);
    sidebar.side = YES;
    header = box(root, NSZeroRect, nil);
    toolbar = box(root, NSZeroRect, nil);
    status = box(root, NSZeroRect, nil);
    shelf = [WorkspaceShelf new];
    [shelf registerForDraggedTypes:@[workspaceNoteType]];
    shelf.moveNote = ^BOOL(NSString *identifier, NSString *folder) {
        return [owner moveNote:identifier toFolder:folder];
    };
    libraryScroll = scrollView(sidebar, shelf);
    outline = [Surface new];
    outlineScroll = scrollView(root, outline);
    source = makeText(YES);
    preview = makeText(NO);
    inlineText = makeText(YES);
    sourceScroll = scrollView(root, source);
    reader = scrollView(root, preview);
    source.textContainerInset = NSMakeSize(22, 28);
    inlineText.textContainerInset = NSMakeSize(12, 11);
    inlineText.wantsLayer = YES;
    inlineText.layer.borderWidth = 1;
    inlineText.layer.cornerRadius = 7;
    inlineText.autoresizingMask = NSViewNotSizable;
    for (NoteView *v in @[ source, inlineText, preview ]) {
        v.delegate = self;
        v.drop = ^(NSArray<NSURL *> *urls) {
            [owner dropped:urls];
        };
        v.imagePaste = ^BOOL(NSData *d) {
            [owner paste:d ext:@"png"];
            return YES;
        };
        if (v == inlineText)
            v.escape = ^{
                [owner act:@"finish" value:@""];
            };
    }
    [source setAccessibilityLabel:@"Markdown"];
    [preview setAccessibilityLabel:T("文档预览", "Document preview")];
    preview.willHit = ^{
        AuroraDelegate *strong = owner;
        if (strong && strong->renderTimer.valid)
            [strong render];
    };
    preview.hit = ^(NSUInteger i) {
        [owner clicked:i];
    };
    grip = [SplitGrip new];
    [root addSubview:grip];
    grip.wantsLayer = YES;
    grip.move = ^(CGFloat x) {
        [owner moveDivider:x];
    };
    for (NSScrollView *v in @[ sourceScroll, reader ]) {
        v.contentView.postsBoundsChangedNotifications = YES;
        [[NSNotificationCenter defaultCenter] addObserver:self
                                                 selector:@selector(scrollChanged:)
                                                     name:NSViewBoundsDidChangeNotification
                                                   object:v.contentView];
    }
    [window center];
    ready = YES;
    [self setMenus:ed->zh()];
    [self openPending];
    [self refresh];
    if (testing) {
        dispatch_async(dispatch_get_main_queue(), ^{
            [self selfTest];
        });
    } else {
        [window makeKeyAndOrderFront:nil];
        [NSApp activateIgnoringOtherApps:YES];
    }
}
- (void)application:(NSApplication *)app openURLs:(NSArray<NSURL *> *)urls {
    for (NSURL *url in urls)
        if (url.isFileURL)
            [pending addObject:url];
    [self openPending];
}
- (void)openPending {
    if (!ready || testing)
        return;
    for (NSURL *u in pending)
        [self act:@"openURL" value:u.path];
    [pending removeAllObjects];
}
- (void)applicationDidBecomeActive:(NSNotification *)n {
    if (!ready || testing)
        return;
    ed->setLocale(localeTag());
    bool dark = [[NSApp.effectiveAppearance
        bestMatchFromAppearancesWithNames:@[ NSAppearanceNameAqua, NSAppearanceNameDarkAqua ]]
        isEqual:NSAppearanceNameDarkAqua];
    if (zh != ed->zh() || (ed->state["appearance"] == "system" && paint.dark != dark))
        [self refresh];
}
- (void)windowDidResize:(NSNotification *)n {
    if (ready && n.object == window)
        [self layout];
}
- (void)moveDivider:(CGFloat)x {
    auto width = NSWidth(sourceScroll.frame) + NSWidth(reader.frame);
    splitRatio = x < 0 ? .5 : std::clamp((x - NSMinX(sourceScroll.frame)) / std::max(1., width), .2, .8);
    [self layout];
}
- (void)scrollChanged:(NSNotification *)n {
    if (syncing || building || mode != Split || !ed->state.value("sync", true))
        return;
    NSScrollView *from = [n.object enclosingScrollView], *to = from == reader ? sourceScroll : reader;
    double a = NSHeight(from.documentView.frame) - from.contentSize.height,
           b = NSHeight(to.documentView.frame) - to.contentSize.height;
    if (a < 1 || b < 1)
        return;
    syncing = true;
    [to.contentView
        scrollToPoint:NSMakePoint(0,
                                  round(std::clamp(NSMinY(from.contentView.bounds) / a, 0., 1.) * b))];
    [to reflectScrolledClipView:to.contentView];
    syncing = false;
}
- (void)feedback:(NSString *)message {
    if (testing) {
        if (!expectStoreFailure)
            fprintf(stderr, "%s\n", message.UTF8String);
        return;
    }
    [notice removeFromSuperview];
    [hideTimer invalidate];
    notice = [NSTextField labelWithString:message];
    notice.font = sys(14);
    notice.textColor = paint.bg;
    notice.backgroundColor = paint.fg;
    notice.drawsBackground = YES;
    notice.alignment = NSTextAlignmentCenter;
    auto width = MIN(NSWidth(root.bounds) - 40, notice.intrinsicContentSize.width + 32);
    notice.frame = rect((NSWidth(root.bounds) - width) / 2, NSHeight(root.bounds) - 92, width, 34);
    notice.wantsLayer = YES;
    notice.layer.cornerRadius = 7;
    notice.layer.masksToBounds = YES;
    [root addSubview:notice];
    hideTimer = [NSTimer scheduledTimerWithTimeInterval:2.4
                                                repeats:NO
                                                  block:^(NSTimer *) {
                                                      [self->notice removeFromSuperview];
                                                  }];
}
- (void)persist {
    try {
        ed->persist();
        storageError = false;
    } catch (...) {
        storageError = true;
        [self feedback:T("草稿保存失败，请另存为", "Draft not saved. Please use Save As.")];
    }
    [self statusChanged];
}
- (void)saveSoon {
    [persistTimer invalidate];
    persistTimer = [NSTimer scheduledTimerWithTimeInterval:.4
                                                   repeats:NO
                                                     block:^(NSTimer *) {
                                                         [self persist];
                                                     }];
}
- (BOOL)windowShouldClose:(NSWindow *)w {
    if (w == window)
        [NSApp terminate:nil];
    return NO;
}
- (NSApplicationTerminateReply)applicationShouldTerminate:(NSApplication *)app {
    if (!ready)
        return NSTerminateNow;
    [self persist];
    if (storageError) {
        NSAlert *a = [NSAlert new];
        a.messageText = T("草稿保存失败，仍要退出？", "Draft not saved. Quit anyway?");
        [a addButtonWithTitle:T("取消", "Cancel")];
        [a addButtonWithTitle:T("退出", "Quit")];
        if ([a runModal] != NSAlertSecondButtonReturn)
            return NSTerminateCancel;
    }
    return NSTerminateNow;
}
#include "mac/Layout.inc"
#include "mac/Composition.inc"
#include "mac/Actions.inc"
#include "mac/Dialogs.inc"
#include "mac/Smoke.inc"
@end
int main() {
    @autoreleasepool {
        [NSApplication sharedApplication];
        AuroraDelegate *__attribute__((objc_precise_lifetime)) delegate = [AuroraDelegate new];
        [NSApp setActivationPolicy:[NSProcessInfo.processInfo.arguments
                                       containsObject:@"--aurora-self-test"]
                                       ? NSApplicationActivationPolicyAccessory
                                       : NSApplicationActivationPolicyRegular];
        NSApp.delegate = delegate;
        [NSApp run];
        (void)delegate;
    }
    return 0;
}
