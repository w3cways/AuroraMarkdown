// The layout coordinates are points, matching the original 60/46/34 pt bars.
- (Tool *)tool:(NSView *)parent
         frame:(NSRect)frame
            op:(NSString *)op
          icon:(NSString *)symbol
         label:(NSString *)title {
    Tool *b = parent == shelf && [op isEqual:@"select"] ? [[WorkspaceNote alloc] initWithFrame:frame]
                                                        : [[Tool alloc] initWithFrame:frame];
    b.title = title ?: @"";
    b.toolTip = title;
    b.op = op;
    b.symbol = symbol;
    b.arg = @"";
    b.radius = 7;
    b.target = self;
    b.action = @selector(press:);
    b.bordered = NO;
    b.font = sys(14);
    b.ink = paint.fg;
    b.alignLeft = title.length && symbol.length;
    if (op.length) {
        double opacity = paint.dark ? .15 : .10;
        if ([symbol isEqual:@"Ellipsis"])
            opacity += paint.dark ? .09 : .07;
        b.hoverColor = [paint.accent colorWithAlphaComponent:opacity];
    }
    [parent addSubview:b];
    return b;
}
- (void)press:(Tool *)b {
    if (!b.op.length)
        return;
    if (settingsPages && [b.op isEqual:@"tab"]) {
        [self switchSettingsTab:b];
        return;
    }
    if (panel.visible) {
        picked = b;
        [NSApp stopModal];
        return;
    }
    [self act:b.op value:b.arg];
}
- (void)mark:(Tool *)b {
    b.fill = paint.tint;
    b.ink = paint.accent;
}
- (void)buildHeader {
    auto &s = ed->state;
    double w = NSWidth(header.bounds);
    header.subviews = @[];
    toolbar.subviews = @[];
    status.subviews = @[];
    auto btn = [&](NSView *v, double x, NSString *a, NSString *ic, NSString *hint) {
        auto b = [self tool:v
                      frame:rect(x, (NSHeight(v.bounds) - 34) / 2, 34, 34)
                         op:a
                       icon:ic
                      label:nil];
        b.toolTip = hint;
        [b setAccessibilityLabel:hint];
        return b;
    };
    auto top = [&](double x, NSString *op, NSString *ic, NSString *hint) {
        return btn(header, x, op, ic, hint);
    };
    top(16, @"aside", @"PanelLeft", T("侧栏", "Sidebar"));
    double x = w - 52;
    top(x, @"more", @"Ellipsis", T("更多", "More"));
    top(x -= 40, @"language", @"Languages", T("界面语言 / Language", "Language / 界面语言"));
    if (w > 665)
        top(x -= 40, @"theme", paint.dark ? @"Sun" : @"Moon", T("切换主题", "Switch theme"));
    top(x -= 40, @"versions", @"History", T("版本历史", "Version history"));
    if (mode == Split) {
        auto b = top(x -= 40, @"sync", @"Link", T("同步滚动", "Sync scroll"));
        if (s.value("sync", true))
            [self mark:b];
    }
    if (focus)
        [self mark:top(x -= 40, @"focus", @"Focus", T("退出专注", "Exit focus"))];
    double width = zh ? 205 : 185;
    x -= width + 14;
    Surface *tabs = box(header, rect(x, 11, width, 38), [paint.bg colorWithAlphaComponent:.6]);
    tabs.edge = paint.line;
    tabs.radius = 9;
    double start = 4;
    for (int i = 0; i < 3; i++) {
        double tabW = i == 0 ? width - 122 : 57;
        Tool *b = [self tool:tabs
                       frame:rect(start, 4, tabW, 30)
                          op:@[ @"live", @"split", @"read" ][i]
                        icon:nil
                       label:@[ T("即时渲染", "Live"), T("分栏", "Split"), T("阅读", "Read") ][i]];
        b.font = sys(13, NSFontWeightSemibold);
        if (i == mode) {
            [self mark:b];
            b.edge = [paint.accent colorWithAlphaComponent:.3];
        }
        start += tabW;
    }
    NSString *name = leaf(ed->doc()),
             *folder = value(ed->doc(), "path").stringByDeletingLastPathComponent;
    if (!folder.length)
        folder = T("工作区", "Workspace");
    if (x > 305) {
        auto fw =
            MIN((x - 95) * .45, [folder sizeWithAttributes:@{NSFontAttributeName : sys(14)}].width + 39);
        auto b = [self tool:header
                      frame:rect(56, 12, fw, 36)
                         op:@"aside"
                       icon:nil
                      label:[folder stringByAppendingString:@"　/"]];
        b.ink = paint.muted;
        b.alignLeft = YES;
        [self tool:header frame:rect(56 + fw, 12, x - fw - 60, 36) op:@"more" icon:nil label:name]
            .alignLeft = YES;
    } else
        [self tool:header frame:rect(53, 12, x - 56, 36) op:@"more" icon:nil label:name].alignLeft = YES;
    ((Tool *)header.subviews.lastObject).font = sys(14, NSFontWeightSemibold);
    box(header, rect(0, 59, w, 1), paint.line);
    x = 14;
    double step = std::clamp((w - 104) / 13., 28., 39.);
    for (NSArray *item in @[
             @[ @"undo", @"Undo2", T("撤销", "Undo") ], @[ @"redo", @"Redo2", T("重做", "Redo") ], @[],
             @[ @"heading", @"Pilcrow", T("标题", "Heading") ], @[ @"bold", @"Bold", T("粗体", "Bold") ],
             @[ @"italic", @"Italic", T("斜体", "Italic") ],
             @[ @"strike", @"Strikethrough", T("删除线", "Strike") ], @[],
             @[ @"link", @"Link", T("链接", "Link") ], @[ @"img", @"Image", T("图片", "Image") ],
             @[ @"code", @"CodeXml", T("代码", "Code") ], @[ @"math", @"Sigma", T("公式", "Math") ], @[],
             @[ @"list", @"List", T("列表", "List") ], @[ @"quote", @"Quote", T("引用", "Quote") ]
         ]) {
        if (!item.count) {
            box(toolbar, rect(x + 6, 15, 1, 16), paint.line);
            x += 14;
            continue;
        }
        auto b = btn(toolbar, x, item[0], item[1], item[2]);
        b.frame = rect(x, 6, MIN(34., step), 34);
        if ([b.op isEqual:@"undo"])
            undoButton = b;
        if ([b.op isEqual:@"redo"])
            redoButton = b;
        x += step;
    }
    bool space = w - x > 116;
    auto b = [self tool:toolbar
                  frame:rect(w - (space ? 112 : 40), 6, space ? 105 : 34, 34)
                     op:@"outline"
                   icon:@"ListTree"
                  label:space ? T("大纲", "Outline") : nil];
    b.toolTip = T("大纲", "Outline");
    if (outlineOpen)
        [self mark:b];
    box(toolbar, rect(0, 45, w, 1), paint.line);
    box(status, rect(0, 0, w, 1), paint.line);
    saveButton = [self tool:status frame:rect(14, 3, 155, 29) op:@"save" icon:@"Check" label:@" "];
    saveButton.font = sys(12);
    saveButton.iconSize = 15;
    details = [self tool:status frame:rect(155, 2, w - 323, 31) op:nil icon:nil label:nil];
    details.alignRight = YES;
    details.ink = paint.muted;
    details.font = sys(12);
    box(status, rect(w - 151, 10, 1, 15), paint.line);
    btn(status, w - 144, @"minus", @"Minus", @"−").ink = paint.accent;
    zoomLabel = [self tool:status frame:rect(w - 109, 2, 54, 31) op:@"reset" icon:nil label:@"100%"];
    zoomLabel.font = sys(12);
    btn(status, w - 54, @"plus", @"Plus", @"+").ink = paint.accent;
    [self statusChanged];
}
- (void)statusChanged {
    undoButton.enabled = ed->canUndo() && mode != Read;
    redoButton.enabled = ed->canRedo() && mode != Read;
    const auto &d = ed->doc();
    bool dirty = d.value("changed", false);
    window.title = [leaf(d) stringByAppendingString:@" · AuroraMarkdown"];
    window.documentEdited = dirty;
    saveButton.title = storageError             ? T("草稿写入失败", "Draft not saved")
                       : dirty                  ? T("待保存", "Save changes")
                       : d.contains("nativeId") ? T("已保存", "Saved")
                                                : T("本地草稿", "Local draft");
    saveButton.symbol = storageError ? @"Info" : dirty ? @"Save" : @"Check";
    saveButton.ink = storageError ? NSColor.systemRedColor : paint.accent;
    size_t count = 0;
    for (unsigned char c : ed->text())
        if ((c & 192) != 128 && !std::isspace(c))
            count++;
    details.title = [NSString
        stringWithFormat:@"%zu %@　 UTF-8　 %@", count, T("字符", "chars"), ns(d.value("eol", "LF"))];
    zoomLabel.title = [NSString stringWithFormat:@"%d%%", ed->state.value("zoom", 100)];
}
- (void)buildShelf {
    [self endFolderEdit];
    [shelf highlightFolder:nil];
    shelf.accent = paint.accent;
    if (sidebar.hidden)
        return;
    auto &s = ed->state;
    double w = NSWidth(sidebar.frame), h = NSHeight(sidebar.frame);
    auto saved = libraryScroll.contentView.bounds.origin;
    for (NSView *v in sidebar.subviews.copy)
        if (v != libraryScroll)
            [v removeFromSuperview];
    shelf.subviews = @[];
    auto item = [&](NSView *p, NSRect r, NSString *a, NSString *ic, NSString *t, NSString *v = @"") {
        auto b = [self tool:p frame:r op:a icon:ic label:t];
        b.arg = v;
        b.alignLeft = t.length > 0;
        return b;
    };
    int mark = std::clamp(s.value("mark", 0), 0, 3);
    Tool *logo = item(sidebar, rect(9, 9, w - 18, 42), @"prefs",
                      @[ @"App", @"Feather", @"Notebook", @"Files" ][mark], @"AuroraMarkdown");
    logo.iconSize = 30;
    logo.font = sys(w < 248 ? 17 : 19, NSFontWeightBold);
    box(sidebar, rect(0, 59, w, 1), paint.line);
    // Keep all four actions on one line, even at the minimum sidebar width.
    const double inset = 14, top = 70, side = 32, gap = 4;
    const double iconsX = w - inset - 3 * side - 2 * gap;
    auto newButton =
        item(sidebar, rect(inset, top, iconsX - 8 - inset, side), @"new", @"Plus", T("新建", "New"));
    newButton.fill = paint.aurora ? rgb("97fee2") : paint.accent;
    newButton.gradient = paint.aurora ? rgb("66cffe") : nil;
    newButton.ink = paint.aurora ? rgb("11213a") : paint.bg;
    newButton.font = sys(14, NSFontWeightSemibold);
    newButton.iconSize = 16;
    auto textWidth = [newButton.title sizeWithAttributes:@{NSFontAttributeName : newButton.font}].width;
    newButton.leadingInset = round((NSWidth(newButton.frame) - textWidth - newButton.iconSize - 8) / 2);
    newButton.toolTip = T("新建文档  ⌘N", "New note  ⌘N");
    [newButton setAccessibilityLabel:T("新建文档", "New note")];
    auto shortcut = [&](int index, NSString *action, NSString *symbol, NSString *hint) {
        auto b =
            item(sidebar, rect(iconsX + index * (side + gap), top, side, side), action, symbol, nil);
        b.toolTip = hint;
        [b setAccessibilityLabel:hint];
    };
    shortcut(0, @"openFolder", @"FolderOpen", T("打开文件夹", "Open folder"));
    shortcut(1, @"recent", @"History", T("最近打开  ⇧⌘O", "Open recent  ⇧⌘O"));
    shortcut(2, @"search", @"Search", T("全文搜索  ⇧⌘F", "Search all files  ⇧⌘F"));
    const double listTop = top + side + 11, footerHeight = side + 16;
    box(sidebar, rect(inset, listTop - 1, w - 2 * inset, 1), paint.line);
    libraryScroll.frame = rect(0, listTop, w - 1, h - listTop - footerHeight);
    double y = 6;
    NSString *workspace = value(s, "workspace");
    const bool shut = s.value("workspaceCollapsed", false);
    auto heading = item(shelf, rect(12, y, w - 91, 32), @"workspaceCollapsed",
                        shut ? @"ChevronRight" : @"ChevronDown",
                        workspace.length ? workspace : T("工作区", "Workspace"));
    heading.iconSize = 14;
    heading.leadingInset = 6;
    heading.font = sys(12, NSFontWeightSemibold);
    heading.ink = paint.muted;
    heading.toolTip = T("拖动文档到这里可移到根目录", "Drop a document here to move it to the root");
    [heading setAccessibilityExpanded:!shut];
    auto workspaceAction = [&](double x, NSString *op, NSString *symbol, NSString *tip) {
        auto b = item(shelf, rect(x, y, 32, 32), op, symbol, nil);
        b.toolTip = tip;
        [b setAccessibilityLabel:tip];
        b.iconSize = 16;
        b.ink = paint.muted;
    };
    workspaceAction(w - 78, @"createFolder", @"FolderPlus", T("新建目录", "New folder"));
    workspaceAction(w - 46, @"open", @"FilePlus2", T("打开文件  ⌘O", "Open file  ⌘O"));
    y += 32;
    for (const auto &entry : ed->sidebarRows()) {
        auto frame = rect(12, y, w - 24, 32);
        double indent = 28 + MIN(entry.depth, 6) * 16;
        if (entry.kind == SidebarRow::Document) {
            auto b = item(shelf, frame, @"select", @"FileText", ns(entry.title), ns(entry.id));
            b.iconSize = 16;
            b.leadingInset = indent;
            b.toolTip = ns(entry.path);
            auto more = [self documentActions:b inView:shelf frame:rect(w - 44, y, 32, 32)];
            b.accessory = more;
            more.ownerRow = b;
            if (s["id"] == entry.id) {
                [self mark:b];
                b.font = sys(14, NSFontWeightMedium);
                more.ink = paint.accent;
            }
        } else {
            bool other = entry.kind == SidebarRow::Other;
            auto b = item(shelf, frame, other ? @"other" : @"tree", @"Folder",
                          other ? T("其他文档", "Other notes") : ns(entry.title), ns(entry.id));
            b.disclosure = entry.collapsed ? @"ChevronRight" : @"ChevronDown";
            b.iconSize = 16;
            b.leadingInset = indent;
            b.font = sys(14, NSFontWeightMedium);
            [b setAccessibilityExpanded:!entry.collapsed];
            if (!other) {
                auto more =
                    item(shelf, rect(w - 44, y, 32, 32), @"folderActions", @"Ellipsis", nil, b.arg);
                more.action = @selector(showRowMenu:);
                more.iconSize = 16;
                more.ink = paint.muted;
                more.toolTip = T("目录操作", "Folder actions");
                [more
                    setAccessibilityLabel:[NSString stringWithFormat:@"%@ · %@", more.toolTip, b.title]];
                more.ownerRow = b;
                b.accessory = more;
                bool editable = entry.canRename;
                __weak AuroraDelegate *owner = self;
                b.menuProvider = ^NSMenu *(NSString *path) {
                    return [owner folderMenu:path editable:editable];
                };
                more.menuProvider = b.menuProvider;
            }
        }
        y += 32;
    }
    shelf.frame = rect(0, 0, w - 1, MAX(y + 12, libraryScroll.contentSize.height));
    [shelf scrollPoint:saved];

    auto footer = box(sidebar, rect(0, h - footerHeight, w - 1, footerHeight),
                      [paint.panel colorWithAlphaComponent:.84]);
    box(footer, rect(0, 0, w - 1, 1), paint.line);
    const double slot = (w - 12) / 3;
    auto footerAction = [&](int index, NSString *action, NSString *symbol, NSString *name) {
        auto b = item(footer, rect(8 + index * slot, (footerHeight - side) / 2, slot - gap, side),
                      action, symbol, nil);
        b.toolTip = name;
        [b setAccessibilityLabel:name];
        return b;
    };
    footerAction(0, @"local", @"HardDrive", T("备份", "Backup"));
    footerAction(1, @"convert", @"ArrowDownUp", T("转换", "Convert"));
    auto preferences = footerAction(2, @"prefs", @"Settings", T("设置", "Settings"));
    preferences.toolTip = T("设置  ⌘,", "Settings  ⌘,");
    box(sidebar, rect(w - 1, 0, 1, h), paint.line);
}

- (void)addRowAction:(NSString *)op
                name:(NSString *)name
                icon:(NSString *)symbol
              target:(NSString *)identifier
              toMenu:(NSMenu *)menu {
    auto item = [menu addItemWithTitle:name action:@selector(contextItem:) keyEquivalent:@""];
    item.target = self;
    item.representedObject = @[ op, identifier ];
    NSFont *font = sys(14);
    auto width = [name sizeWithAttributes:@{NSFontAttributeName : font}].width;
    auto b = [[RowMenuButton alloc] initWithFrame:rect(0, 0, MAX(146., ceil(width) + 54), 30)];
    b.autoresizingMask = NSViewWidthSizable;
    b.title = name;
    b.font = font;
    b.bordered = NO;
    b.symbol = symbol;
    b.tint = paint.tint;
    BOOL destructive = [op isEqual:@"trashDoc"] || [op isEqual:@"deleteFolder"];
    b.ink = destructive ? rgb(paint.dark ? "ff8c87" : "c62932") : paint.fg;
    b.activeInk = destructive ? b.ink : paint.accent;
    b.target = b;
    b.action = @selector(activateItem:);
    [b setAccessibilityRole:NSAccessibilityMenuItemRole];
    [b setAccessibilityLabel:name];
    [b addTrackingArea:[[NSTrackingArea alloc]
                           initWithRect:NSZeroRect
                                options:NSTrackingActiveAlways | NSTrackingMouseEnteredAndExited |
                                        NSTrackingInVisibleRect | NSTrackingEnabledDuringMouseDrag
                                  owner:b
                               userInfo:nil]];
    item.view = b;
}
- (NSMenu *)folderMenu:(NSString *)path editable:(BOOL)editable {
    auto menu = [NSMenu new];
    menu.appearance = window.appearance;
    [self addRowAction:@"createFolder"
                  name:T("新建子目录", "New subfolder")
                  icon:@"FolderPlus"
                target:path
                toMenu:menu];
    if (editable) {
        [self addRowAction:@"renameFolder"
                      name:T("重命名目录", "Rename folder")
                      icon:@"PenLine"
                    target:path
                    toMenu:menu];
        [menu addItem:NSMenuItem.separatorItem];
        [self addRowAction:@"deleteFolder"
                      name:T("删除目录", "Delete folder")
                      icon:@"Trash2"
                    target:path
                    toMenu:menu];
    }
    return menu;
}
- (void)beginFolderEdit:(NSString *)path creating:(BOOL)create {
    [self endFolderEdit];
    Tool *row = nil;
    for (Tool *b in shelf.subviews) {
        if ([b isKindOfClass:Tool.class] && [b.arg isEqual:path] &&
            [b.op isEqual:path.length ? @"tree" : @"workspaceCollapsed"]) {
            row = b;
            break;
        }
    }
    if (!row)
        return;
    if (create) {
        // Reserve a temporary row under the parent without committing an empty
        // folder or changing the previous disclosure state on cancellation.
        double y = NSMaxY(row.frame);
        for (NSView *v in shelf.subviews)
            if (NSMinY(v.frame) >= y)
                v.frame = NSOffsetRect(v.frame, 0, 32);
        [shelf setFrameSize:NSMakeSize(NSWidth(shelf.frame), NSHeight(shelf.frame) + 32)];
        pendingFolder = [self tool:shelf
                             frame:rect(12, y, NSWidth(shelf.frame) - 24, 32)
                                op:nil
                              icon:@"Folder"
                             label:nil];
        pendingFolder.alignLeft = YES;
        pendingFolder.iconSize = 16;
        pendingFolder.leadingInset = path.length ? MIN(row.leadingInset + 16, 124.) : 28;
        pendingFolder.ink = paint.accent;
        row = pendingFolder;
    }
    [shelf scrollRectToVisible:row.frame];
    double right = NSMaxX(row.frame);
    double x = MIN(right - 112, NSMinX(row.frame) + row.leadingInset + row.iconSize + 2);
    folderName = [[NSTextField alloc] initWithFrame:rect(x, NSMinY(row.frame) + 3, right - x, 26)];
    folderName.identifier = path;
    folderName.stringValue = create ? T("新建目录", "New folder") : row.title;
    folderName.font = row.font;
    folderName.textColor = paint.fg;
    folderName.backgroundColor = paint.bg;
    folderName.maximumNumberOfLines = 1;
    folderName.cell.scrollable = YES;
    folderName.delegate = self;
    folderName.toolTip = T("回车确认，Esc 取消", "Return to confirm, Esc to cancel");
    [folderName
        setAccessibilityLabel:create ? T("新建目录", "New folder") : T("重命名目录", "Rename folder")];
    [shelf addSubview:folderName];
    [folderName selectText:nil];
}
- (void)endFolderEdit {
    if (!folderName)
        return;
    folderName.delegate = nil;
    [folderName abortEditing];
    [folderName removeFromSuperview];
    folderName = nil;
    if (pendingFolder) {
        double y = NSMaxY(pendingFolder.frame);
        [pendingFolder removeFromSuperview];
        pendingFolder = nil;
        for (NSView *v in shelf.subviews)
            if (NSMinY(v.frame) >= y)
                v.frame = NSOffsetRect(v.frame, 0, -32);
        [shelf setFrameSize:NSMakeSize(NSWidth(shelf.frame), NSHeight(shelf.frame) - 32)];
    }
}
- (void)folderError:(const std::exception &)error {
    string code = error.what();
    [self feedback:code == "duplicate" ? T("该目录下已有同名项目", "Name already in use")
                   : code == "path"    ? T("请输入有效的目录名称", "Enter a valid folder name")
                   : code == "bound"   ? T("不能修改磁盘目录", "Cannot change a disk folder")
                   : code == "missing" ? T("找不到文档或目录", "Document or folder not found")
                                       : T("无法保存更改，已保留原位置",
                                           "Could not save changes. The original location was kept.")];
}
- (void)rebuildWorkspaceShowing:(NSString *)op identifier:(NSString *)identifier {
    [self buildShelf];
    [self buildHeader];
    if (!identifier.length)
        return;
    for (Tool *b in shelf.subviews)
        if ([b isKindOfClass:Tool.class] && [b.op isEqual:op] && [b.arg isEqual:identifier]) {
            [shelf scrollRectToVisible:b.frame];
            break;
        }
}
- (void)finishFolderEdit:(BOOL)commit {
    NSString *destination = nil;
    if (commit) {
        auto name = [folderName.stringValue
            stringByTrimmingCharactersInSet:NSCharacterSet.whitespaceAndNewlineCharacterSet];
        NSString *path = folderName.identifier;
        try {
            if (pendingFolder) {
                ed->createFolder(utf(path), utf(name));
                if (!path.length)
                    path = value(ed->state, "workspace");
            } else {
                ed->renameFolder(utf(path), utf(name));
                path = path.stringByDeletingLastPathComponent;
            }
            destination = [path stringByAppendingPathComponent:name];
        } catch (const std::exception &error) {
            [self folderError:error];
            [folderName.currentEditor selectAll:nil];
            return;
        }
    }
    [self endFolderEdit];
    if (commit)
        [self rebuildWorkspaceShowing:@"tree" identifier:destination];
    [window makeFirstResponder:mode == Split ? source : editing ? inlineText : preview];
}
- (BOOL)moveNote:(NSString *)identifier toFolder:(NSString *)folder {
    const auto key = utf(identifier);
    try {
        ed->moveDocument(key, utf(folder));
    } catch (const std::exception &error) {
        [self folderError:error];
        return NO;
    }
    [self rebuildWorkspaceShowing:@"select" identifier:identifier];
    for (const auto &doc : ed->state.at("docs")) {
        if (doc.at("id") == key) {
            if (doc.contains("sourcePath"))
                [self feedback:T("已在工作区移动，磁盘文件位置不变",
                                 "Moved in the workspace. The file stays in place on disk.")];
            break;
        }
    }
    return YES;
}

// Build menus on demand, since a workspace can have thousands of rows.
- (Tool *)documentActions:(Tool *)row inView:(NSView *)view frame:(NSRect)frame {
    auto more = [self tool:view frame:frame op:@"documentActions" icon:@"Ellipsis" label:nil];
    more.arg = row.arg;
    more.action = @selector(showRowMenu:);
    more.iconSize = 16;
    more.ink = paint.muted;
    more.toolTip = T("文档操作", "Document actions");
    [more setAccessibilityLabel:[NSString stringWithFormat:@"%@ · %@", more.toolTip, row.title]];
    __weak AuroraDelegate *owner = self;
    row.menuProvider = ^NSMenu *(NSString *identifier) {
        return [owner contextMenu:identifier];
    };
    more.menuProvider = row.menuProvider;
    return more;
}
- (void)showRowMenu:(Tool *)b {
    NSMenu *menu = b.menuProvider(b.arg);
    NSPoint anchor = NSMakePoint(NSMaxX(b.bounds) + 2, NSMinY(b.bounds));
    [menu popUpMenuPositioningItem:nil atLocation:anchor inView:b];
}
- (NSMenu *)contextMenu:(NSString *)identifier {
    auto &s = ed->state;
    string key = utf(identifier);
    const auto &docs = s.at("docs");
    auto found =
        std::find_if(docs.begin(), docs.end(), [&](const Json &d) { return d.at("id") == key; });
    if (found == docs.end())
        return nil;
    const auto &d = *found;
    NSMenu *menu = [NSMenu new];
    menu.appearance = window.appearance;
    [self addRowAction:@"removeDoc"
                  name:T("从工作区移除", "Remove from workspace")
                  icon:@"X"
                target:identifier
                toMenu:menu];
    if (!d.value("nativeId", "").empty() && d.contains("base") && d.at("base").is_string())
        [self addRowAction:@"trashDoc"
                      name:T("删除源文件", "Move original to Trash")
                      icon:@"Trash2"
                    target:identifier
                    toMenu:menu];
    return menu;
}
- (void)contextItem:(NSMenuItem *)m {
    NSArray<NSString *> *args = m.representedObject;
    NSString *op = args[0], *arg = args[1];
    if (panel.visible) {
        picked = [Tool new];
        picked.op = op;
        picked.arg = arg;
        [NSApp stopModal];
        return;
    }
    [self act:op value:arg];
}
- (void)refresh {
    auto &s = ed->state;
    if (zh != ed->zh())
        [self setMenus:ed->zh()];
    bool dark =
        s["appearance"] == "system"
            ? [[NSApp.effectiveAppearance
                  bestMatchFromAppearancesWithNames:@[ NSAppearanceNameAqua, NSAppearanceNameDarkAqua ]]
                  isEqual:NSAppearanceNameDarkAqua]
            : s["appearance"] == "dark";
    paint.set(dark ? s.value("dark", 10) : s.value("light", 0));
    window.appearance =
        [NSAppearance appearanceNamed:dark ? NSAppearanceNameDarkAqua : NSAppearanceNameAqua];
    root.fill = paint.bg;
    sidebar.fill = paint.panel;
    header.fill = paint.aurora ? paint.panel : paint.bg;
    sidebar.glow = header.glow = paint.aurora ? rgb("51e9ed") : nil;
    toolbar.fill = paint.aurora && !paint.dark ? rgb("f9fbff") : paint.soft;
    status.fill = paint.bg;
    outline.fill = paint.soft;
    grip.layer.backgroundColor = paint.line.CGColor;
    for (NSView *v in @[ root, sidebar, header, toolbar, status, outline ])
        v.needsDisplay = YES;
    for (NoteView *v in @[ source, inlineText, preview ]) {
        v.textColor = paint.fg;
        v.insertionPointColor = paint.accent;
        v.selectedTextAttributes =
            @{NSBackgroundColorAttributeName : paint.tint, NSForegroundColorAttributeName : paint.fg};
    }
    inlineText.layer.backgroundColor = paint.soft.CGColor;
    inlineText.layer.borderColor = [paint.accent colorWithAlphaComponent:.6].CGColor;
    changing = true;
    if (mode == Split && ![source.string isEqual:ns(ed->text())])
        source.string = ns(ed->text());
    changing = false;
    [self layout];
}
- (void)layout {
    if (building)
        return;
    building = true;
    double W = NSWidth(root.bounds), H = NSHeight(root.bounds);
    double left = collapsed || focus ? 0 : std::clamp(round(W * .205), 224., 290.);
    double w = W - left, top = mode == Read ? 60 : 106, h = H - top - 34;
    double aside = outlineOpen ? MIN(240., w * .27) : 0, available = w - aside;
    double split = mode == Split ? round(available * splitRatio) : 0;
    sidebar.hidden = left == 0;
    sidebar.frame = rect(0, 0, left, H);
    header.frame = rect(left, 0, w, 60);
    toolbar.frame = rect(left, 60, w, 46);
    toolbar.hidden = mode == Read;
    status.frame = rect(left, H - 34, w, 34);
    sourceScroll.hidden = grip.hidden = mode != Split;
    if (mode == Split)
        sourceScroll.frame = rect(left, top, split - 2, h);
    grip.frame = rect(left + split - 2, top, 4, h);
    reader.frame = rect(left + split + (split ? 2 : 0), top, available - split - (split ? 2 : 0), h);
    outlineScroll.hidden = !outlineOpen;
    outlineScroll.frame = rect(W - aside, top, aside, h);
    [self buildHeader];
    [self buildShelf];
    [self render];
    building = false;
}
