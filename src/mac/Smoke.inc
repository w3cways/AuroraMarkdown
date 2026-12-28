// Exercise real AppKit controls against a temporary profile, without activating
// a user window or touching a user's file bindings.
- (void)endTest:(int)code {
    [NSFileManager.defaultManager removeItemAtPath:testSupport error:nil];
    fflush(stderr);
    exit(code);
}
- (NSString *)capture:(NSString *)name {
    [root layoutSubtreeIfNeeded];
    [root displayIfNeeded];
    auto bitmap = [root bitmapImageRepForCachingDisplayInRect:root.bounds];
    [root cacheDisplayInRect:root.bounds toBitmapImageRep:bitmap];
    NSData *data = [bitmap representationUsingType:NSBitmapImageFileTypePNG properties:@{}];
    NSString *path =
        [NSFileManager.defaultManager.currentDirectoryPath stringByAppendingPathComponent:name];
    if (![data writeToFile:path atomically:YES])
        throw std::runtime_error("capture");
    return path;
}
- (void)selfTest {
    auto check = [](bool condition, const char *what) {
        if (!condition)
            throw std::runtime_error(what);
    };
    try {
        check(ready && zh && blocks.size() >= 7 && [preview.string containsString:@"时间复杂度"],
              "first render");
        check([preview.string containsString:@"T(n)"] && [preview.string containsString:@"function"],
              "code & math");
        check([preview.string containsString:@"\uFFFC"], "diagram");
        NSString *image = [self capture:@"macOS-test.png"];
        // Capture both localized sample workspaces before the test profile
        // receives any edits. Switching just the UI language keeps note text.
        auto initialEditor = std::move(ed);
        for (const char *locale : {"zh", "en"}) {
            ed = std::make_unique<Editor>(*library, locale);
            ed->state["closed"] = Json::array();
            ed->state["appearance"] = "light";
            mode = Live;
            outlineOpen = true;
            [self refresh];
            [self capture:[NSString stringWithFormat:@"native-%s.png", locale]];
            ed->state["appearance"] = "dark";
            mode = Split;
            outlineOpen = false;
            [self refresh];
            [self capture:[NSString stringWithFormat:@"split-%s.png", locale]];
        }
        ed = std::move(initialEditor);
        mode = Live;
        [self refresh];
        auto findButton = [](NSView *view, NSString *op, NSString *identifier = nil) -> Tool * {
            for (Tool *b in view.subviews)
                if ([b isKindOfClass:Tool.class] && [b.op isEqual:op] &&
                    (!identifier || [b.arg isEqual:identifier]))
                    return b;
            return nil;
        };
        auto footerButton = [&](NSString *op) -> Tool * {
            for (NSView *view in sidebar.subviews)
                if (auto b = findButton(view, op))
                    return b;
            return nil;
        };
        auto checkShortcuts = [&] {
            auto first = findButton(sidebar, @"new");
            check(first && first.title.length && !findButton(sidebar, @"commands"), "primary shortcut");
            double x = NSMaxX(first.frame);
            for (NSString *op in @[ @"openFolder", @"recent", @"search" ]) {
                auto b = findButton(sidebar, op);
                check(b && b.toolTip.length && b.symbol.length && !b.title.length &&
                          NSMinY(b.frame) == NSMinY(first.frame) && NSMinX(b.frame) >= x &&
                          NSWidth(b.frame) >= 32 && NSHeight(b.frame) >= 32,
                      "one row of shortcuts");
                x = NSMaxX(b.frame);
            }
            check(x <= NSWidth(sidebar.bounds) && NSMinY(libraryScroll.frame) > NSMaxY(first.frame) &&
                      NSMinY(libraryScroll.frame) <= NSMaxY(first.frame) + 12 &&
                      shelf.subviews.firstObject == findButton(shelf, @"workspaceCollapsed"),
                  "workspace directly below shortcuts");
            auto footer = footerButton(@"local").superview;
            check(footer && NSMinY(footer.frame) == NSMaxY(libraryScroll.frame) &&
                      NSMaxY(footer.frame) == NSHeight(sidebar.bounds) && NSHeight(footer.frame) == 48,
                  "compact footer below workspace");
            x = 0;
            for (NSArray *action in @[
                     @[ @"local", T("备份", "Backup") ], @[ @"convert", T("转换", "Convert") ],
                     @[ @"prefs", T("设置", "Settings") ]
                 ]) {
                auto b = findButton(footer, action[0]);
                check(b && !b.title.length && b.symbol.length && [b.toolTip hasPrefix:action[1]] &&
                          [b.accessibilityLabel isEqual:action[1]] && NSMinX(b.frame) >= x &&
                          NSHeight(b.frame) >= 32 && NSMidY(b.frame) == NSMidY(footer.bounds) &&
                          NSContainsRect(footer.bounds, b.frame),
                      "icon-only footer with localized tooltip and accessible name");
                x = NSMaxX(b.frame);
            }
        };
        checkShortcuts();
        auto fullSize = root.frame.size;
        [window setContentSize:NSMakeSize(800, 560)];
        [self layout];
        checkShortcuts();
        [self capture:@"macOS-compact.png"];
        [window setContentSize:fullSize];
        [self layout];
        [self press:findButton(shelf, @"workspaceCollapsed")];
        check(!findButton(shelf, @"tree") && !findButton(shelf, @"select") &&
                  findButton(shelf, @"createFolder"),
              "collapse workspace");
        [self press:findButton(shelf, @"workspaceCollapsed")];
        NSString *current = value(ed->state, "id");
        auto folder = findButton(shelf, @"tree", @"技术笔记");
        auto folderAction = [&](NSString *path, NSString *title) {
            auto b = findButton(shelf, @"tree", path);
            check(b && b.menuProvider, "folder row");
            auto option = [b.menuProvider(path) itemWithTitle:title];
            check(option != nil, "folder menu item");
            [self contextItem:option];
        };
        check([folder.accessory.op isEqual:@"folderActions"] && !folder.showsAccessory,
              "folder actions");
        folder.hovered = YES;
        [self capture:@"macOS-folder.png"];
        folderAction(@"技术笔记", @"重命名目录");
        check(folderName.currentEditor && [folderName.stringValue isEqual:@"技术笔记"] && !panel &&
                  !shade,
              "inline rename field");
        auto typeName = [&](NSString *name, SEL key) {
            auto input = (NSTextView *)folderName.currentEditor;
            [input insertText:name replacementRange:NSMakeRange(0, input.string.length)];
            [input doCommandBySelector:key];
        };
        typeName(@"读书笔记", @selector(insertNewline:));
        check(folderName && ed->doc().at("path") == "技术笔记/渲染流程.md", "reject existing folder");
        typeName(@"取消更名", @selector(cancelOperation:));
        check(!folderName && ed->doc().at("path") == "技术笔记/渲染流程.md", "cancel rename");
        [self contextItem:[folder.menuProvider(folder.arg) itemWithTitle:@"重命名目录"]];
        [self capture:@"macOS-folder-rename.png"];
        typeName(@"开发笔记", @selector(insertNewline:));
        check(!folderName && [current isEqual:value(ed->state, "id")] &&
                  ed->doc().at("path") == "开发笔记/渲染流程.md" &&
                  findButton(shelf, @"tree", @"开发笔记"),
              "rename from context menu");
        folderAction(@"开发笔记", @"重命名目录");
        typeName(@"技术笔记", @selector(insertNewline:));
        check(ed->doc().at("path") == "技术笔记/渲染流程.md", "restore sample directory");
        NSString *other = value(ed->state["docs"].at(1), "id");
        auto add = findButton(shelf, @"createFolder");
        [self press:add];
        check(folderName && pendingFolder && !panel && !shade, "inline folder creation");
        typeName(@"未创建", @selector(cancelOperation:));
        check(!pendingFolder && !findButton(shelf, @"tree", @"未创建"), "cancel new folder");
        [self press:add];
        typeName(@"项目文档", @selector(insertNewline:));
        folderAction(@"项目文档", @"新建子目录");
        [self capture:@"macOS-folder-create.png"];
        typeName(@"接口", @selector(insertNewline:));
        auto drop = [&](NSString *path) {
            auto from = findButton(shelf, @"select", other);
            auto to = findButton(shelf, path.length ? @"tree" : @"workspaceCollapsed", path);
            check(from && to, "drag endpoints");
            [shelf highlightFolder:to];
            check([shelf dropNote:from atPoint:NSMakePoint(NSMidX(to.frame), NSMidY(to.frame))] &&
                      !shelf.dropRow && [current isEqual:value(ed->state, "id")],
                  "drop without switching");
        };
        drop(@"项目文档/接口");
        check(ed->state.at("docs")[1]["path"] == "项目文档/接口/接口规范.md", "move into new directory");
        [self capture:@"macOS-folder-move.png"];
        folderAction(@"项目文档", @"删除目录");
        check(findButton(shelf, @"tree", @"项目文档") != nil, "cancel delete folder");
        drop(@"");
        check(ed->state.at("docs")[1]["path"] == "接口规范.md", "drop to workspace root");
        drop(@"技术笔记");
        ed->deleteFolder("项目文档/接口");
        ed->deleteFolder("项目文档");
        [self buildShelf];
        auto row = findButton(shelf, @"select", other);
        check(row && row.accessory.action == @selector(showRowMenu:) && !row.showsAccessory,
              "document menu target");
        row.hovered = YES;
        check(row.showsAccessory && findButton(shelf, @"select", current).showsAccessory,
              "hover and active menu buttons");
        auto menu = row.accessory.menuProvider(other);
        check(menu.numberOfItems == 1 && [menu itemWithTitle:@"从工作区移除"] &&
                  ![menu itemWithTitle:@"删除源文件"],
              "draft context menu");
        [menu performActionForItemAtIndex:0];
        check([value(ed->state, "id") isEqual:current] && findButton(shelf, @"select", other) &&
                  row.accessory.hoverColor.alphaComponent > row.hoverColor.alphaComponent,
              "cancel removal without changing the active document");
        for (NSString *action in
             @[ @"search", @"commands", @"more", @"versions", @"recent", @"language" ])
            [self dialog:action];
        [self press:footerButton(@"local")];
        [self press:footerButton(@"convert")];
        for (int tab = 0; tab < 5; ++tab) {
            settingsTab = tab;
            [self press:footerButton(@"prefs")];
        }
        settingsTab = 0;
        auto settingsView = [[Surface alloc] initWithFrame:rect(0, 0, 844, 615)];
        [self showSettings:settingsView];
        auto tabs = settingsView.subviews.firstObject.subviews;
        [self press:(Tool *)tabs[1]];
        auto page = settingsPages[@1];
        auto slider = settings[@"size"];
        double initialSize = slider.doubleValue;
        slider.doubleValue = 21;
        for (int i : {2, 3, 4, 0, 1, 1}) {
            [self press:(Tool *)tabs[i]];
            check(settingsTab == i && settingsPages[@(i)] && !settingsPages[@(i)].hidden,
                  "settings tab active");
        }
        check(settingsPages.count == 5 && settingsPages[@1] == page && settings[@"size"] == slider &&
                  slider.doubleValue == 21,
              "reuse settings page and preserve changes");
        slider.doubleValue = initialSize;
        [self applySettings];
        settingsTab = 0;
        [self act:@"lang" value:@"en"];
        check(!zh, "English");
        checkShortcuts();
        check([[self contextMenu:other] itemWithTitle:@"Remove from workspace"] &&
                  [[self folderMenu:@"技术笔记" editable:YES] itemWithTitle:@"Delete folder"],
              "English menu labels");
        [self capture:@"macOS-english.png"];
        [self act:@"lang" value:@"system"];
        check(zh, "system");
        [self act:@"split" value:@""];
        [self capture:@"macOS-split.png"];
        [source setSelectedRange:NSMakeRange(2, 3)];
        folderAction(@"读书笔记", @"重命名目录");
        [folderName.currentEditor insertText:@"临时改名"];
        [window makeFirstResponder:source];
        check(!folderName && findButton(shelf, @"tree", @"读书笔记") &&
                  NSEqualRanges(source.selectedRange, NSMakeRange(2, 3)),
              "cancel rename on focus loss");
        auto file = fs::u8path(utf(testSupport)) / "测试.md";
        writeFile(file, "# Title\n\nHello **world**.\n\n| A | B |\n|---|---|\n| 1 | 2 |");
        [self act:@"openURL" value:ns(file.u8string())];
        check(source.string.length && [preview.string containsString:@"world"], "open");
        auto fileMenu = [self contextMenu:value(ed->state, "id")];
        auto trash = [fileMenu itemWithTitle:@"删除源文件"];
        auto remove = [fileMenu itemWithTitle:@"从工作区移除"];
        check(fileMenu.numberOfItems == 2 && remove && trash &&
                  [trash.representedObject[1] isEqual:value(ed->state, "id")],
              "source menu");
        auto menuButton = (RowMenuButton *)remove.view;
        check([menuButton.tint isEqual:paint.tint] && [menuButton.activeInk isEqual:paint.accent] &&
                  [menuButton.accessibilityLabel isEqual:remove.title],
              "themed document menu");
        [fileMenu performActionForItemAtIndex:1]; // The isolated profile always cancels the warning.
        check(fs::exists(file) && [leaf(ed->doc()) isEqual:@"测试.md"], "cancel trash");
        [self act:@"live" value:@""];
        [self startBlock:1];
        check([inlineText.string isEqual:@"Hello **world**."], "block range");
        [inlineText insertText:@"极光 🌙" replacementRange:NSMakeRange(0, 5)];
        [self render];
        check([preview.string containsString:@"极光 🌙"], "inline edit");
        [self capture:@"macOS-inline.png"];
        [inlineText insertText:@"短" replacementRange:NSMakeRange(0, inlineText.string.length)];
        check(renderTimer.valid, "render scheduled");
        preview.willHit();
        [self clicked:ranges.at(2).location + 1];
        check([inlineText.string hasPrefix:@"| A |"], "rapid paragraph switch");
        [self act:@"undo" value:@""];
        [self finishBlock];
        [self act:@"split" value:@""];
        [undoButton performClick:nil];
        check([source.string containsString:@"Hello"], "toolbar undo");
        [redoButton performClick:nil];
        check([source.string containsString:@"极光 🌙"], "toolbar redo");
        [source setSelectedRange:NSMakeRange(2, 5)];
        [self act:@"bold" value:@""];
        check([source.string hasPrefix:@"# **Title**"], "format");
        [source insertText:@"标题" replacementRange:source.selectedRange];
        [self finishBlock];
        check([preview.string containsString:@"标题"], "split flush");
        [self act:@"save" value:@""];
        check(readFile(file) == ed->text() && [source.string hasPrefix:@"# **标题**"], "save");
        [self act:@"read" value:@""];
        check(toolbar.hidden && sourceScroll.hidden, "read");
        [self act:@"theme" value:@""];
        [self act:@"outline" value:@""];
        check(!outlineScroll.hidden && outline.subviews.count > 0, "outline");
        [self act:@"jump" value:@"0"];
        [self capture:@"macOS-read.png"];
        [self persist];
        check(!storageError && fs::exists(file.parent_path() / "workspace.json"), "persist");
        [self act:@"split" value:@""];
        auto statePath = file.parent_path() / "workspace.json";
        auto old = ed->state.at("id").get<string>();
        fs::rename(statePath, file.parent_path() / "previous.json");
        fs::create_directory(statePath);
        expectStoreFailure = true;
        [self act:@"select" value:value(ed->state.at("docs").front(), "id")];
        expectStoreFailure = false;
        check(storageError && [source.string isEqual:ns(ed->text())], "failed save cannot mix drafts");
        fs::remove(statePath);
        [self act:@"select" value:ns(old)];
        [self persist];
        check(!storageError && readFile(file) == ed->text(), "save recovery");
        [self act:@"create" value:@"New draft"];
        check(editing && ed->text() == "# New draft\n\n", "draft");
        [inlineText insertText:@"First paragraph" replacementRange:NSMakeRange(0, 0)];
        check(ed->text() == "# New draft\n\nFirst paragraph", "draft text");
        [self finishBlock];
        ed->create("Charts", R"MD(# 图表 · Charts

~~~mermaid
sequenceDiagram
  participant A as 桌面端
  participant B as 本地文件
  A->>B: 保存笔记
  B-->>A: 写入成功
~~~

~~~mermaid
pie showData
  title 项目进度
  "完成" : 9
  "待办" : 3
~~~
)MD");
        [self act:@"theme" value:@""];
        [self act:@"outline" value:@""];
        check([[preview.string componentsSeparatedByString:@"\uFFFC"] count] == 3,
              "pie and sequence diagrams");
        [self capture:@"macOS-charts.png"];
        [self act:@"select" value:ns(old)];
        [self act:@"split" value:@""];
        auto png = [NSData dataWithContentsOfURL:[NSBundle.mainBundle URLForResource:@"sidebar"
                                                                       withExtension:@"png"]];
        check(png.length > 0, "image fixture");
        [source setSelectedRange:NSMakeRange(source.string.length, 0)];
        [self paste:png ext:@"png"];
        check(ed->text().find("](./images/") != string::npos &&
                  [preview.string containsString:@"\uFFFC"],
              "image paste");
        [self act:@"undo" value:@""];
        check(readFile(file) == ed->text(), "image undo");
        fprintf(
            stderr,
            "AppKit self-test OK: folder rename, live, split, read, language, outline, table, format, "
            "edit, undo, redo, save\n");
        if ([NSProcessInfo.processInfo.arguments containsObject:@"--aurora-ocr-test"]) {
            [self recognize:[NSURL fileURLWithPath:image] seq:-1];
            return;
        }
        [self endTest:0];
    } catch (const std::exception &e) {
        fprintf(stderr, "AppKit self-test failed: %s\n", e.what());
        [self endTest:3];
    }
}
