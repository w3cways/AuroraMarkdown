- (void)filterOptions {
    NSString *filter = query.stringValue.lowercaseString;
    BOOL search = [dialogKind isEqual:@"search"];
    std::map<string, NSString *> snippets;
    if (search && filter.length) {
        for (auto &d : ed->state.at("docs"))
            @autoreleasepool {
                NSString *body = value(d, "txt"), *path = value(d, "path");
                auto match = [body rangeOfString:filter options:NSCaseInsensitiveSearch];
                if (match.location == NSNotFound &&
                    ![path localizedCaseInsensitiveContainsString:filter])
                    continue;
                NSUInteger a =
                    match.location == NSNotFound || match.location < 18 ? 0 : match.location - 18;
                auto range = [body
                    rangeOfComposedCharacterSequencesForRange:NSMakeRange(a, MIN(body.length - a, 92))];
                snippets[d.at("id").get<string>()] =
                    [[body substringWithRange:range] stringByReplacingOccurrencesOfString:@"\n"
                                                                               withString:@" "];
            }
    }
    double y = 0;
    highlighted = -1;
    for (Tool *m in rowMenus.allValues)
        m.hidden = YES;
    for (Tool *b in choices) {
        bool show = !filter.length || (search && [b.op isEqual:@"select"]
                                           ? snippets.count(utf(b.arg)) > 0
                                           : [b.title localizedCaseInsensitiveContainsString:filter] ||
                                                 [b.op localizedCaseInsensitiveContainsString:filter]);
        b.hidden = !show;
        if (!show)
            continue;
        if (highlighted < 0)
            highlighted = [choices indexOfObjectIdenticalTo:b];
        b.fill = nil;
        b.frame = rect(0, y, NSWidth(b.frame), NSHeight(b.frame));
        if ([b.op isEqual:@"select"] && NSWidth(b.frame) < NSWidth(results.frame)) {
            Tool *m = rowMenus[b.arg];
            m.hidden = NO;
            m.frame = rect(NSWidth(b.frame) + 2, y + 6, 37, 38);
            if (search)
                b.subtitle = filter.length ? snippets[utf(b.arg)] : b.toolTip;
            b.needsDisplay = YES;
        }
        y += NSHeight(b.frame) + 3;
    }
    if (highlighted >= 0 && query)
        choices[highlighted].fill = paint.tint;
    noResults.hidden = y > 0;
    results.frame = rect(0, 0, NSWidth(results.frame), MAX(50., y));
    [results scrollPoint:NSZeroPoint];
}
- (void)controlTextDidChange:(NSNotification *)n {
    if (n.object == query)
        [self filterOptions];
}
- (void)controlTextDidEndEditing:(NSNotification *)n {
    if (n.object == folderName)
        [self endFolderEdit];
}
- (BOOL)control:(NSControl *)control textView:(NSTextView *)view doCommandBySelector:(SEL)sel {
    if (control == folderName) {
        if (sel == @selector(insertNewline:) || sel == @selector(cancelOperation:)) {
            [self finishFolderEdit:sel == @selector(insertNewline:)];
            return YES;
        }
        return NO;
    }
    if (control != query)
        return NO;
    if (sel == @selector(cancelOperation:)) {
        [NSApp abortModal];
        return YES;
    }
    if (sel == @selector(insertNewline:)) {
        if (highlighted >= 0)
            [self press:choices[highlighted]];
        return YES;
    }
    if (sel == @selector(moveDown:) || sel == @selector(moveUp:)) {
        NSInteger count = choices.count;
        if (!count || highlighted < 0)
            return YES;
        choices[highlighted].fill = nil;
        choices[highlighted].needsDisplay = YES;
        do {
            highlighted = (highlighted + (sel == @selector(moveDown:) ? 1 : -1) + count) % count;
        } while (choices[highlighted].hidden);
        choices[highlighted].fill = paint.tint;
        choices[highlighted].needsDisplay = YES;
        [results scrollRectToVisible:choices[highlighted].frame];
        return YES;
    }
    return NO;
}
- (void)showVersion:(NSPopUpButton *)sender {
    auto &versions = ed->doc().at("versions");
    NSInteger i = sender.indexOfSelectedItem;
    restoreButton.enabled = i >= 0 && size_t(i) < versions.size();
    restoreButton.arg = ns(std::to_string(i));
    snapshotText.string =
        restoreButton.enabled ? value(versions[i], "txt") : T("还没有快照", "No snapshots yet");
    [snapshotText scrollPoint:NSZeroPoint];
}
- (Tool *)primary:(Tool *)b {
    b.fill = paint.aurora ? rgb("99fae2") : paint.accent;
    b.gradient = paint.aurora ? rgb("6cd6ff") : nil;
    b.ink = paint.aurora ? rgb("14203b") : paint.bg;
    b.font = sys(14, NSFontWeightSemibold);
    return b;
}
- (void)showSettings:(Surface *)content {
    settings = [NSMutableDictionary dictionary];
    settingsPages = [NSMutableDictionary dictionary];
    Surface *nav = box(content, rect(0, 60, 170, NSHeight(content.bounds) - 60), paint.panel);
    NSArray *names = @[
        T("外观与配色", "Appearance"), T("字体与排版", "Typography"), T("编辑器", "Editor"),
        T("历史与备份", "Backups"), T("通用", "General")
    ];
    for (NSInteger i = 0; i < 5; i++) {
        auto b = [self tool:nav
                      frame:rect(10, 14 + i * 44, 150, 39)
                         op:@"tab"
                       icon:@[ @"Palette", @"Type", @"PenLine", @"HardDrive", @"Settings" ][i]
                      label:names[i]];
        b.arg = ns(std::to_string(i));
    }
    [self switchSettingsTab:(Tool *)nav.subviews[settingsTab]];
}
// A tab change stays in the current modal session. Cache the page controls
// until the panel closes so edits, focus and scroll positions survive a switch.
- (void)switchSettingsTab:(Tool *)button {
    NSInteger index = button.arg.integerValue;
    if (index == settingsTab && settingsPages[@(index)])
        return;
    auto old = settingsPages[@(settingsTab)];
    settingsTab = index;
    if (!settingsPages[@(index)])
        settingsPages[@(index)] = [self settingsPage:button.title inView:button.superview.superview];
    old.hidden = YES;
    settingsPages[@(index)].hidden = NO;
    for (Tool *tab in button.superview.subviews) {
        tab.fill = tab == button ? paint.tint : nil;
        tab.ink = tab == button ? paint.accent : paint.fg;
        [tab setAccessibilitySelected:tab == button];
        tab.needsDisplay = YES;
    }
}
- (NSScrollView *)settingsPage:(NSString *)name inView:(NSView *)content {
    auto &s = ed->state;
    double width = NSWidth(content.bounds), h = NSHeight(content.bounds);
    auto body = [Surface new];
    auto sc = scrollView(content, body);
    sc.frame = rect(170, 60, width - 170, h - 60);
    double w = width - 212;
    auto title = [&](NSString *label, double y) {
        Tool *t = [self tool:body frame:rect(10, y, w, 30) op:nil icon:nil label:label];
        t.alignLeft = YES;
        t.font = sys(14, NSFontWeightSemibold);
        return t;
    };
    title(name, 16).font = sys(20, NSFontWeightBold);
    auto popup = [&](NSString *name, NSString *key, NSArray *names, NSArray *values, double y) {
        title(name, y);
        auto menu = [[NSPopUpButton alloc] initWithFrame:rect(w - 204, y, 226, 32) pullsDown:NO];
        for (NSUInteger i = 0; i < values.count; i++) {
            [menu addItemWithTitle:names[i]];
            menu.lastItem.representedObject = values[i];
            if ([values[i] isEqual:value(s, utf(key).c_str())])
                [menu selectItem:menu.lastItem];
        }
        settings[key] = menu;
        [body addSubview:menu];
    };
    auto action = [&](NSString *command, NSString *icon, NSString *text, double y) {
        auto b = [self tool:body frame:rect(20, y, w, 38) op:command icon:icon label:text];
        b.edge = paint.line;
        return b;
    };
    double size = 492;
    switch (settingsTab) {
    case 0: {
        popup(T("应用外观", "App theme"), @"appearance",
              @[ T("跟随系统", "System"), T("浅色模式", "Light"), T("深色模式", "Dark") ],
              @[ @"system", @"light", @"dark" ], 58);
        double cw = floor(w / 5.);
        for (int i = 0; i < 20; i++) {
            auto &theme = themes[i];
            double x = 21 + (i % 5) * cw, y = (i < 10 ? 139 : 330) + (i % 10 / 5) * 72;
            if (i % 10 == 0)
                title(i ? T("深色模式", "Dark") : T("浅色模式", "Light"), y - 34);
            Tool *b = [self tool:body frame:rect(x, y, cw - 9, 40) op:@"palette" icon:nil label:@"Aa"];
            b.fill = rgb(theme.bg);
            b.ink = rgb(theme.fg);
            b.font = sys(17, NSFontWeightSemibold);
            b.edge = s[i < 10 ? "light" : "dark"] == i ? paint.accent : paint.line;
            b.arg = ns(std::to_string(i));
            b.dot = rgb(theme.accent);
            b.alignLeft = YES;
            auto cap = [self tool:body
                            frame:rect(x, y + 40, cw - 9, 23)
                               op:@"palette"
                             icon:nil
                            label:ns(zh ? theme.zh : theme.en)];
            cap.arg = b.arg;
            cap.font = sys(12);
        }
        break;
    }
    case 1: {
        NSMutableOrderedSet *families = [NSMutableOrderedSet
            orderedSetWithObjects:@"", @"PingFang SC", @"Microsoft YaHei", @"Songti SC", @"Georgia",
                                  @"Menlo", @"Arial", nil];
        [families addObjectsFromArray:fontAliases.allKeys];
        [families addObjectsFromArray:NSFontManager.sharedFontManager.availableFontFamilies];
        for (auto key : {"body", "heading", "code"})
            [families addObject:value(s, key)];
        NSMutableArray *labels = [families.array mutableCopy];
        labels[0] = T("系统默认", "System default");
        popup(T("正文", "Body"), @"body", labels, families.array, 60);
        popup(T("标题", "Headings"), @"heading", labels, families.array, 99);
        popup(T("代码", "Code"), @"code", labels, families.array, 138);
        double y = 184;
        for (NSArray *r in @[
                 @[ @"size", T("字号", "Size"), @13, @30, @1 ],
                 @[ @"leading", T("行高", "Line height"), @1.2, @2.4, @.05 ],
                 @[ @"width", T("行宽", "Width"), @440, @1200, @10 ],
                 @[ @"spacing", T("段落间距", "Spacing"), @0, @42, @1 ],
                 @[ @"indent", T("首行缩进", "Indent"), @0, @4, @.5 ]
             ]) {
            title(r[1], y);
            double a = [r[2] doubleValue], b = [r[3] doubleValue], step = [r[4] doubleValue];
            auto slider = [NSSlider sliderWithValue:s.value(utf(r[0]), a)
                                           minValue:a
                                           maxValue:b
                                             target:self
                                             action:@selector(slider:)];
            slider.frame = rect(165, y + 4, w - 220, 24);
            slider.identifier = r[0];
            slider.altIncrementValue = step;
            auto cap = title(@"", y);
            cap.frame = rect(w - 58, y, 75, 30);
            cap.identifier = [r[0] stringByAppendingString:@"Value"];
            [body addSubview:slider];
            settings[r[0]] = slider;
            [self slider:slider];
            y += 43;
        }
        action(@"importFont", @"Plus", T("添加自定义字体", "Import custom font"), 406);
        action(@"family", @"Type", T("输入本机字体族名", "Use local font family"), 451);
        size = 505;
        break;
    }
    case 2: {
        double y = 68;
        for (NSArray *props in @[
                 @[ @"focus", T("专注模式", "Focus mode"), @(focus) ],
                 @[ @"typewriter", T("打字机滚动", "Typewriter scrolling"), @(typewriter) ],
                 @[ @"sync", T("分栏同步滚动", "Sync scroll"), @(s.value("sync", true)) ]
             ]) {
            auto b = [NSButton checkboxWithTitle:props[1] target:nil action:nil];
            b.state = [props[2] boolValue] ? NSControlStateValueOn : NSControlStateValueOff;
            b.frame = rect(21, y, w, 35);
            y += 46;
            [body addSubview:b];
            settings[props[0]] = b;
        }
        title(T("图片", "Images"), 225);
        action(@"zip", @"Archive", T("下载含图片的 ZIP", "Download ZIP with images"), 272);
        break;
    }
    case 3: {
        action(@"versions", @"FileClock", T("版本历史", "Version history"), 65);
        action(@"backup", @"Download", T("导出本地备份", "Export local backup"), 119);
        action(@"recover", @"FolderOpen", T("从备份恢复", "Restore a backup"), 173);
        break;
    }
    case 4: {
        popup(T("界面语言", "Language"), @"lang",
              @[ T("跟随系统", "System default"), @"简体中文", @"English" ],
              @[ @"system", @"zh", @"en" ], 62);
        title(T("工作区图标", "Workspace icon"), 125);
        for (int i = 0; i < 4; i++) {
            auto button = [self tool:body
                               frame:rect(20 + i * 58, 175, 48, 44)
                                  op:@"mark"
                                icon:@[ @"App", @"Feather", @"Notebook", @"Files" ][i]
                               label:nil];
            button.arg = ns(std::to_string(i));
            button.edge = paint.line;
            if (s["mark"] == i)
                [self mark:button];
        }
        Tool *commands = action(@"commands", @"Command", T("命令面板", "Command palette"), 250);
        commands.shortcut = @"⌘K";
        commands.keyEquivalent = @"k";
        commands.keyEquivalentModifierMask = NSEventModifierFlagCommand;
        break;
    }
    }
    body.frame = rect(0, 0, width - 170, MAX(size, h - 60));
    return sc;
}
- (void)slider:(NSSlider *)slider {
    for (Tool *cap in slider.superview.subviews)
        if ([cap.identifier isEqual:[slider.identifier stringByAppendingString:@"Value"]]) {
            cap.title = [NSString stringWithFormat:@"%g", slider.doubleValue];
            break;
        }
}
- (void)applySettings {
    for (NSString *k in settings) {
        NSControl *control = settings[k];
        if ([control isKindOfClass:NSPopUpButton.class])
            ed->state[utf(k)] = utf(((NSPopUpButton *)control).selectedItem.representedObject);
        else if ([control isKindOfClass:NSSlider.class]) {
            double raw = control.doubleValue;
            if ([k isEqual:@"leading"] || [k isEqual:@"indent"])
                ed->state[utf(k)] = round(raw * 100) / 100;
            else
                ed->state[utf(k)] = (int)std::round(raw);
        } else if ([k isEqual:@"focus"])
            focus = control.integerValue != 0;
        else if ([k isEqual:@"typewriter"])
            typewriter = control.integerValue != 0;
        else if ([k isEqual:@"sync"])
            ed->state["sync"] = control.integerValue != 0;
    }
    settings = nil;
    settingsPages = nil;
}
- (void)dialog:(NSString *)name {
    if (panel.visible)
        return;
    auto &s = ed->state;
    NSString *title = @{
        @"commands" : T("命令面板", "Command palette"),
        @"search" : T("全文搜索", "Search all files"),
        @"more" : T("文档与工具", "Document tools"),
        @"language" : T("界面语言", "Language"),
        @"recent" : T("最近打开", "Recent"),
        @"local" : T("本地备份", "Local backup"),
        @"versions" : T("版本历史", "Version history"),
        @"convert" : T("格式转换", "Convert"),
        @"speech" : T("录音转写", "Transcription"),
        @"prefs" : T("设置", "Settings")
    }[name];
    bool prefs = [name isEqual:@"prefs"];
    bool searchable = [@[ @"commands", @"search", @"more" ] containsObject:name];
    bool versions = [name isEqual:@"versions"];
    auto is = [&](NSString *v) { return [v isEqual:name]; };
    bool convert = is(@"convert");
    double w = MIN(NSWidth(root.bounds) - 36, prefs ? 844. : convert ? 650. : 560.);
    double h = MIN(NSHeight(root.bounds) - 34, prefs             ? 615.
                                               : versions        ? 390.
                                               : is(@"language") ? 245.
                                               : is(@"speech")   ? 292.
                                               : is(@"local")    ? 266.
                                               : convert         ? 462.
                                                                 : 524.);
    panel = [[PalettePanel alloc] initWithContentRect:rect(0, 0, w, h)
                                            styleMask:NSWindowStyleMaskBorderless
                                              backing:NSBackingStoreBuffered
                                                defer:NO];
    panel.releasedWhenClosed = NO;
    panel.opaque = NO;
    panel.backgroundColor = NSColor.clearColor;
    panel.hasShadow = YES;
    panel.appearance = window.appearance;
    panel.level = NSModalPanelWindowLevel;
    auto content = [[Surface alloc] initWithFrame:rect(0, 0, w, h)];
    content.fill = paint.bg;
    content.wantsLayer = YES;
    content.layer.cornerRadius = 15;
    content.layer.masksToBounds = YES;
    panel.contentView = content;
    dialogKind = name;
    rowMenus = [NSMutableDictionary dictionary];
    picked = nil;
    if (versions)
        title = [NSString stringWithFormat:@"%@    %@", title, leaf(ed->doc())];
    auto heading = [self tool:content frame:rect(10, 8, w - 85, 43) op:nil icon:nil label:title];
    heading.font = sys(17, NSFontWeightBold);
    heading.alignLeft = YES;
    box(content, rect(0, 59, w, 1), paint.line);
    auto close = [self tool:content frame:rect(w - 50, 13, 34, 34) op:@"close" icon:@"X" label:nil];
    close.keyEquivalent = @"\x1b";
    close.toolTip = T("关闭", "Close");
    if (searchable) {
        query = [[NSSearchField alloc] initWithFrame:rect(22, 76, w - 44, 33)];
        query.placeholderString =
            is(@"search") ? T("文档名或正文", "Title or content") : T("查找命令…", "Find command…");
        query.delegate = self;
        query.font = sys(15);
        [content addSubview:query];
        panel.initialFirstResponder = query;
    }
    choices = [NSMutableArray array];
    double y = searchable ? 121 : 75;
    if (!prefs) {
        results = [[Surface alloc] initWithFrame:rect(0, 0, w - 44, 1)];
        auto sc = scrollView(content, results);
        sc.frame = rect(22, y, w - 44, h - y - 16);
    }
    double width = w - 44;
    if (searchable) {
        noResults = [NSTextField labelWithString:T("没有匹配的结果", "No matches")];
        noResults.frame = rect(0, 12, width, 24);
        noResults.textColor = paint.muted;
        noResults.alignment = NSTextAlignmentCenter;
        [results addSubview:noResults];
    }
    auto row = [&](NSString *action, NSString *symbol, NSString *text, NSString *val = @"") {
        auto b = [self tool:results frame:rect(0, 0, width, 38) op:action icon:symbol label:text];
        b.arg = val;
        b.alignLeft = YES;
        [choices addObject:b];
        return b;
    };
    auto doc = [&](const Json &d) {
        Tool *b = row(@"select", @"FileText", value(d, "path"), value(d, "id"));
        b.frame = rect(0, 0, width - 39, 52);
        b.toolTip = b.subtitle = value(d, "path");
        b.title = leaf(d);
        b.shortcut = dateString(d.value("time", 0.));
        rowMenus[b.arg] = [self documentActions:b inView:results frame:rect(width - 39, 0, 37, 38)];
    };
    auto note = [&](NSString *msg, NSRect frame) {
        auto label = [NSTextField wrappingLabelWithString:msg];
        label.font = sys(14);
        label.textColor = paint.muted;
        label.frame = frame;
        [results addSubview:label];
    };
    auto remove = [&](const Json &d) {
        row(@"removeDoc", @"X", T("从工作区移除", "Remove from workspace"), value(d, "id"));
        if (d.contains("nativeId") && d.contains("base"))
            row(@"trashDoc", @"Trash2", T("删除源文件", "Move original to Trash"), value(d, "id")).ink =
                NSColor.systemRedColor;
    };
    if (prefs)
        [self showSettings:content];
    else if (versions) {
        auto &items = ed->doc()["versions"];
        auto snap = [self tool:results
                         frame:rect(width - 166, 0, 166, 35)
                            op:@"snapshot"
                          icon:@"Plus"
                         label:T("保存当前版本", "Save snapshot")];
        snap.edge = paint.line;
        note(T("本地快照，最多 24 份", "Up to 24 local snapshots"), rect(0, 8, width - 175, 29));
        snapshotPicker = [[NSPopUpButton alloc] initWithFrame:rect(0, 48, width, 34) pullsDown:NO];
        snapshotPicker.target = self;
        snapshotPicker.action = @selector(showVersion:);
        for (auto &d : items)
            [snapshotPicker.menu
                addItemWithTitle:[NSString stringWithFormat:@"%@    ·    %lu %@",
                                                            dateString(d.value("time", 0.)),
                                                            (unsigned long)value(d, "txt").length,
                                                            T("字符", "chars")]
                          action:nil
                   keyEquivalent:@""];
        [results addSubview:snapshotPicker];
        if (items.size())
            [snapshotPicker selectItemAtIndex:0];
        snapshotText = [[NSTextView alloc] initWithFrame:rect(0, 0, width, h - 246)];
        snapshotText.editable = NO;
        snapshotText.font = sys(15);
        snapshotText.textContainerInset = NSMakeSize(13, 12);
        snapshotText.backgroundColor = paint.soft;
        snapshotText.textColor = paint.fg;
        auto sc = scrollView(results, snapshotText);
        sc.frame = rect(0, 94, width, h - 246);
        restoreButton = [self primary:[self tool:results
                                           frame:rect(width - 162, h - 133, 162, 36)
                                              op:@"restore"
                                            icon:nil
                                           label:T("恢复此版本", "Restore version")]];
        [self showVersion:snapshotPicker];
        results.frame = rect(0, 0, width, h - 91);
    } else if (convert) {
        auto section = [&](double y, NSString *t) {
            auto b = [self tool:results frame:rect(0, y, width, 28) op:nil icon:nil label:t];
            b.alignLeft = YES;
            b.font = sys(14, NSFontWeightSemibold);
        };
        double y = 0;
        for (NSInteger i = 0; i < 2; i++) {
            section(y, i ? T("导出当前文档", "Export current note")
                         : T("转为 Markdown", "Import as Markdown"));
            double x = 0;
            y += 36;
            NSArray *items = i ? @[
@[@"Markdown",@"md"],
@[@"HTML",@"html"],
@[@"PDF",@"pdf"],
@[@"Word .docx",@"docx"],
@[@"EPUB",@"epub"],
@[@"RTF",@"rtf"],
@[@"OpenDocument",@"odt"],
@[@"LaTeX",@"tex"],
@[T("纯文本","Text"),@"txt"]] : @[
@[@"Word",@"docx,doc,rtf"],
@[@"PowerPoint",@"pptx"],
@[@"Excel",@"xlsx"],
@[@"HTML",@"html,htm"],
@[@"EPUB",@"epub"],
@[@"PDF",@"pdf"],
@[@"OpenDocument",@"odt,ods,odp"],
@[@"CSV / TSV",@"csv,tsv"],
@[@"JSON / XML",@"json,xml"],
@[@"RTF / DOC",@"rtf,doc"]];
            for (NSArray *item in items) {
                double cw =
                    ceil([item[0] sizeWithAttributes:@{NSFontAttributeName : sys(14)}].width) + 25;
                if (x + cw > width) {
                    x = 0;
                    y += 40;
                }
                auto b = [self tool:results
                              frame:rect(x, y, cw, 33)
                                 op:i ? @"export" : @"import"
                               icon:nil
                              label:item[0]];
                b.arg = item[1];
                b.edge = paint.line;
                x += cw + 7;
            }
            y += 50;
        }
        [self tool:results
             frame:rect(0, y, 205, 35)
                op:@"ocr"
              icon:@"ScanText"
             label:T("图片文字识别", "Recognize text")]
            .edge = paint.line;
        [self tool:results
             frame:rect(213, y, 200, 35)
                op:@"speech"
              icon:@"AudioLines"
             label:T("录音转写", "Transcribe audio")]
            .edge = paint.line;
        note(T("本机转换，主要保留文字和标题。导入 PDF 需要文字层，导出时可在打印窗口保存为 PDF。",
               "Local conversion keeps text and headings. PDF import requires a text layer. Save as PDF "
               "from the print dialog."),
             rect(5, y + 53, width - 10, 65));
        results.frame = rect(0, 0, width, y + 117);
    } else if (is(@"language")) {
        for (NSArray *opt in @[
                 @[ @"system", T("跟随系统", "System default") ], @[ @"zh", @"简体中文" ],
                 @[ @"en", @"English" ]
             ]) {
            auto b = row(@"lang", @"Languages", opt[1], opt[0]);
            if (s["lang"] == utf(opt[0]))
                b.shortcut = @"✓";
        }
    } else if (is(@"speech")) {
        for (NSArray *a in @[
                 @[ @"zh-CN", @"普通话" ], @[ @"en-US", @"English" ], @[ @"ja-JP", @"日本語" ],
                 @[ @"ko-KR", @"한국어" ]
             ])
            row(@"transcribe", @"AudioLines", a[1], a[0]);
    } else if (is(@"local")) {
        size_t n = 0;
        for (auto &d : s["docs"])
            n += d["versions"].size();
        row(nil, @"Files", T("文档副本", "Documents")).shortcut = ns(std::to_string(s["docs"].size()));
        row(nil, @"History", T("本地版本", "Snapshots")).shortcut = ns(std::to_string(n));
        row(@"recover", @"FolderOpen", T("从备份恢复副本", "Restore copies from backup"));
        [self primary:row(@"backup", @"Download",
                          T("导出本地备份 JSON（不含图片和字体）",
                            "Export JSON backup (excludes images and fonts)"))];
    } else if (is(@"recent")) {
        for (auto &id : s["recent"])
            for (auto &d : s["docs"])
                if (d["id"] == id) {
                    doc(d);
                    break;
                }
        if (!choices.count)
            row(nil, @"History", T("暂无记录", "No recent documents"));
        else
            row(@"clear", @"X", T("清空最近打开", "Clear recent list"));
    } else if (is(@"search")) {
        for (const auto &d : s["docs"])
            doc(d);
    } else {
        for (NSArray *a in @[
                 @[ @"new", @"FilePlus2", T("新建文档", "New note"), @"⌘N" ],
                 @[ @"open", @"FileInput", T("打开文件", "Open file"), @"⌘O" ],
                 @[ @"openFolder", @"FolderOpen", T("打开文件夹", "Open folder") ],
                 @[ @"recent", @"History", T("最近打开", "Recent"), @"⌘⇧O" ],
                 @[ @"save", @"Save", T("保存", "Save"), @"⌘S" ],
                 @[ @"saveAs", @"FileDown", T("另存为", "Save as…"), @"⌘⇧S" ],
                 @[ @"zip", @"Archive", T("下载含图片的 ZIP", "Download ZIP with images") ],
                 @[ @"reload", @"RefreshCw", T("从磁盘重新载入", "Reload from disk") ],
                 @[ @"language", @"Languages", T("界面语言", "Language") ],
                 @[ @"rename", @"SquarePen", T("重命名副本", "Rename copy") ],
                 @[ @"versions", @"FileClock", T("版本历史", "Version history") ],
                 @[
                     @"focus", @"Focus",
                     focus ? T("退出专注", "Exit focus") : T("专注模式", "Focus mode")
                 ],
                 @[
                     @"typewriter", @"TextCursorInput",
                     typewriter ? T("关闭打字机滚动", "Turn off typewriter")
                                : T("打字机滚动", "Typewriter")
                 ],
                 @[ @"outline", @"ListTree", T("大纲", "Outline") ],
                 @[ @"search", @"Search", T("全文搜索", "Search"), @"⌘⇧F" ],
                 @[ @"convert", @"ArrowDownUp", T("格式转换", "Convert") ],
                 @[ @"local", @"HardDrive", T("本地备份", "Local backup") ],
                 @[ @"prefs", @"Settings", T("设置", "Settings"), @"⌘," ]
             ]) {
            if ([a[0] isEqual:@"reload"] && !ed->doc().contains("nativeId"))
                continue;
            auto b = row(a[0], a[1], a[2]);
            if (a.count > 3)
                b.shortcut = a[3];
        }
        row(@"export", @"Download", T("下载 Markdown", "Download Markdown"), @"md");
        remove(ed->doc());
    }
    if (!prefs && !convert && !versions)
        [self filterOptions];
    shade = box(root, root.bounds, [rgb("192531") colorWithAlphaComponent:.23]);
    shade.autoresizingMask = NSViewWidthSizable | NSViewHeightSizable;
    [panel setFrameOrigin:NSMakePoint(round(NSMidX(window.frame) - w / 2),
                                      round(NSMidY(window.frame) - h / 2))];
    if (testing) {
        if (searchable) {
            query.stringValue = is(@"search") ? @"渲染" : @"save";
            [self filterOptions];
            if (highlighted < 0)
                throw std::runtime_error("search");
        }
        [content layoutSubtreeIfNeeded];
        auto bitmap = [content bitmapImageRepForCachingDisplayInRect:content.bounds];
        [content cacheDisplayInRect:content.bounds toBitmapImageRep:bitmap];
        NSString *path = [NSString stringWithFormat:@"macOS-%@-%ld.png", name, (long)settingsTab];
        [[bitmap representationUsingType:NSBitmapImageFileTypePNG properties:@{}] writeToFile:path
                                                                                   atomically:YES];
    } else
        [NSApp runModalForWindow:panel];
    [panel orderOut:nil];
    [shade removeFromSuperview];
    Tool *selected = picked;
    picked = nil;
    query = nil;
    results = nil;
    panel = nil;
    choices = nil;
    rowMenus = nil;
    snapshotText = nil;
    snapshotPicker = nil;
    restoreButton = nil;
    shade = nil;
    if (prefs) {
        [self applySettings];
        if ([selected.op isEqual:@"palette"])
            s[selected.arg.intValue < 10 ? "light" : "dark"] = selected.arg.intValue;
        if ([selected.op isEqual:@"mark"])
            s["mark"] = selected.arg.intValue;
        if ([selected.op isEqual:@"family"]) {
            auto family = [self prompt:T("本机字体族名", "Local font family")
                           defaultText:value(s, "body")];
            if (family.length)
                s["body"] = utf(family);
        }
        [self refresh];
        [self saveSoon];
        if (selected &&
            [@[ @"palette", @"mark", @"family", @"importFont" ] containsObject:selected.op]) {
            if ([selected.op isEqual:@"importFont"])
                [self act:@"importFont" value:@""];
            dispatch_async(dispatch_get_main_queue(), ^{
                [self act:@"prefs" value:@""];
            });
            return;
        }
    }
    noResults = nil;
    if (selected.op.length && ![selected.op isEqual:@"close"])
        [self act:selected.op value:selected.arg];
}

- (BOOL)newNote:(NSString *)proposed {
    double w = 455, h = 290;
    auto body = [[Surface alloc] initWithFrame:rect(0, 0, w, h)];
    body.fill = paint.bg;
    body.wantsLayer = YES;
    body.layer.cornerRadius = 14;
    body.layer.masksToBounds = YES;
    panel = [[PalettePanel alloc] initWithContentRect:body.frame
                                            styleMask:NSWindowStyleMaskBorderless
                                              backing:NSBackingStoreBuffered
                                                defer:NO];
    panel.contentView = body;
    panel.hasShadow = YES;
    panel.opaque = NO;
    panel.backgroundColor = NSColor.clearColor;
    panel.appearance = window.appearance;
    panel.releasedWhenClosed = NO;
    auto title = [&](NSString *t, double y, double size) {
        auto label = [self tool:body frame:rect(12, y, w - 24, 32) op:nil icon:nil label:t];
        label.font = sys(size, NSFontWeightSemibold);
        label.alignLeft = YES;
        return label;
    };
    title(T("新建文档", "New document"), 10, 17);
    box(body, rect(0, 52, w, 1), paint.line);
    auto input = [[NSTextField alloc] initWithFrame:rect(22, 69, w - 44, 32)];
    input.font = sys(15);
    input.stringValue = proposed;
    input.placeholderString = T("文档名称", "Title");
    [body addSubview:input];
    panel.initialFirstResponder = input;
    auto dir = [[NSPopUpButton alloc] initWithFrame:rect(20, 137, w - 40, 31) pullsDown:NO];
    [body addSubview:dir];
    title(T("保存在工作区", "Workspace folder"), 105, 14);
    [dir addItemWithTitle:T("根目录", "Root")];
    NSString *workspace = value(ed->state, "workspace");
    dir.lastItem.representedObject = workspace.length ? [workspace stringByAppendingString:@"/"] : @"";
    for (const auto &entry : ed->folderPaths()) {
        auto path = ns(entry);
        [dir addItemWithTitle:[path stringByAppendingString:@"/"]];
        dir.lastItem.representedObject = dir.lastItem.title;
        if ([value(ed->doc(), "path").stringByDeletingLastPathComponent isEqual:path])
            [dir selectItem:dir.lastItem];
    }
    title(T("文档先存为本地草稿，首次保存时选择文件位置。",
            "A local draft is created first. Choose its location on Save."),
          181, 13)
        .ink = paint.muted;
    auto cancel = [self tool:body
                       frame:rect(w - 210, h - 58, 86, 35)
                          op:@"close"
                        icon:nil
                       label:T("取消", "Cancel")];
    auto create = [self primary:[self tool:body
                                     frame:rect(w - 112, h - 58, 90, 35)
                                        op:@"accept"
                                      icon:nil
                                     label:T("创建", "Create")]];
    cancel.edge = paint.line;
    cancel.keyEquivalent = @"\x1b";
    create.keyEquivalent = @"\r";
    picked = nil;
    shade = box(root, root.bounds, [rgb("192531") colorWithAlphaComponent:.23]);
    [panel setFrameOrigin:NSMakePoint(round(NSMidX(window.frame) - w / 2),
                                      round(NSMidY(window.frame) - h / 2))];
    if (testing)
        picked = create;
    else
        [NSApp runModalForWindow:panel];
    [panel orderOut:nil];
    [shade removeFromSuperview];
    shade = nil;
    panel = nil;
    if (picked != create)
        return NO;
    picked = nil;
    NSString *name = [input.stringValue
        stringByTrimmingCharactersInSet:NSCharacterSet.whitespaceAndNewlineCharacterSet];
    if ([name.pathExtension.lowercaseString isEqual:@"md"])
        name = name.stringByDeletingPathExtension;
    if (!name.length || [name containsString:@"/"])
        throw std::runtime_error("path");
    string path = utf(dir.selectedItem.representedObject) + utf(name) + ".md";
    for (const auto &d : ed->state.at("docs"))
        if (d["path"] == path)
            throw std::runtime_error("duplicate");
    ed->create(path, "# " + utf(name) + "\n\n");
    return YES;
}
