- (BOOL)confirm:(NSString *)title description:(NSString *)description button:(NSString *)button {
    if (testing)
        return NO;
    NSAlert *a = [NSAlert new];
    a.messageText = title;
    a.informativeText = description;
    [a addButtonWithTitle:T("取消", "Cancel")];
    [a addButtonWithTitle:button];
    return [a runModal] == NSAlertSecondButtonReturn;
}
- (NSString *)prompt:(NSString *)title defaultText:(NSString *)initial {
    NSAlert *a = [NSAlert new];
    a.messageText = title;
    NSTextField *field = [[NSTextField alloc] initWithFrame:rect(0, 0, 350, 28)];
    field.stringValue = initial ?: @"";
    field.font = sys(15);
    a.accessoryView = field;
    [a addButtonWithTitle:T("确定", "OK")];
    [a addButtonWithTitle:T("取消", "Cancel")];
    a.window.initialFirstResponder = field;
    [field selectText:nil];
    return [a runModal] == NSAlertFirstButtonReturn
               ? [field.stringValue
                     stringByTrimmingCharactersInSet:NSCharacterSet.whitespaceAndNewlineCharacterSet]
               : nil;
}
- (void)reply:(long)i data:(const Json &)result error:(NSString *)error {
    if (testing && i == -1) {
        bool ok = !error && result.is_string() && result.get<string>().find("Aurora") != string::npos;
        fprintf(stderr, "On-device OCR %s\n", ok ? "passed" : "failed");
        [self endTest:ok ? 0 : 6];
        return;
    }
    if (error || !result.is_string()) {
        [self feedback:[error isEqual:@"speech"] ? T("请检查语音识别权限与本机离线模型",
                                                     "Check speech permission and the on-device model")
                                                 : T("未识别到文字", "No text recognized")];
        return;
    }
    [self act:@"captured" value:ns(result.get<string>())];
}
- (void)recognize:(NSURL *)url seq:(long)i {
    dispatch_async(dispatch_get_global_queue(QOS_CLASS_USER_INITIATED, 0), ^{
        VNRecognizeTextRequest *r = [VNRecognizeTextRequest new];
        r.recognitionLevel = VNRequestTextRecognitionLevelAccurate;
        r.recognitionLanguages = @[ @"zh-Hans", @"zh-Hant", @"en-US", @"ja-JP", @"ko-KR" ];
        r.automaticallyDetectsLanguage = YES;
        VNImageRequestHandler *handler = [[VNImageRequestHandler alloc] initWithURL:url options:@{}];
        NSMutableArray *lines = [NSMutableArray array];
        if ([handler performRequests:@[ r ] error:nil])
            for (VNRecognizedTextObservation *v in r.results) {
                NSString *s = [v topCandidates:1].firstObject.string;
                if (s.length)
                    [lines addObject:s];
            }
        dispatch_async(dispatch_get_main_queue(), ^{
            [self reply:i
                   data:utf([lines componentsJoinedByString:@"\n"])
                  error:lines.count ? nil : @"vision"];
        });
    });
}
- (void)transcribe:(NSURL *)url seq:(long)i tag:(NSString *)tag {
    [SFSpeechRecognizer requestAuthorization:^(SFSpeechRecognizerAuthorizationStatus authorization) {
        dispatch_async(dispatch_get_main_queue(), ^{
            self->recognizer =
                [[SFSpeechRecognizer alloc] initWithLocale:[NSLocale localeWithLocaleIdentifier:tag]];
            if (authorization != SFSpeechRecognizerAuthorizationStatusAuthorized ||
                !self->recognizer.supportsOnDeviceRecognition) {
                [self reply:i data:nullptr error:@"speech"];
                return;
            }
            SFSpeechURLRecognitionRequest *r = [[SFSpeechURLRecognitionRequest alloc] initWithURL:url];
            r.requiresOnDeviceRecognition = YES;
            r.shouldReportPartialResults = NO;
            self->speechTask = [self->recognizer
                recognitionTaskWithRequest:r
                             resultHandler:^(SFSpeechRecognitionResult *result, NSError *e) {
                                 if (e || result.final) {
                                     [self reply:i
                                            data:utf(result.bestTranscription.formattedString)
                                           error:e ? @"speech" : nil];
                                     self->speechTask = nil;
                                 }
                             }];
        });
    }];
}
- (void)importFile:(const Path &)path {
    NSString *name = ns(path.filename().u8string()), *ext = name.pathExtension.lowercaseString;
    NSURL *url = [NSURL fileURLWithPath:ns(path.u8string())];
    string text;
    if (fs::file_size(path) > (48u << 20))
        throw std::runtime_error("too-large");
    if ([ext isEqual:@"pdf"]) {
        PDFDocument *pdf = [[PDFDocument alloc] initWithURL:url];
        if (!pdf || pdf.isLocked || !pdf.string.length)
            throw std::runtime_error("pdf");
        text = utf(pdf.string);
    } else if ([ext isEqual:@"doc"] || [ext isEqual:@"rtf"]) {
        auto type = [ext isEqual:@"doc"] ? NSDocFormatTextDocumentType : NSRTFTextDocumentType;
        auto str = [[NSAttributedString alloc] initWithData:[NSData dataWithContentsOfURL:url]
                                                    options:@{NSDocumentTypeDocumentOption : type}
                                         documentAttributes:nil
                                                      error:nil];
        if (!str)
            throw std::runtime_error("format");
        text = utf(str.string);
    } else
        text = importDocument(path);
    ed->create(utf(name.stringByDeletingPathExtension) + ".md", text);
}
- (void)export:(NSString *)format {
    if ([format isEqual:@"pdf"]) {
        [self finishBlock];
        NSPrintInfo *info = NSPrintInfo.sharedPrintInfo.copy;
        [info setHorizontalPagination:NSPrintingPaginationModeFit];
        [[NSPrintOperation printOperationWithView:preview
                                        printInfo:info] runOperationModalForWindow:window
                                                                          delegate:nil
                                                                    didRunSelector:NULL
                                                                       contextInfo:nullptr];
        return;
    }
    auto name = leaf(ed->doc());
    auto title = utf(name.stringByDeletingPathExtension);
    auto ext = utf(format);
    auto path = pick("export", fs::u8path(title + "." + ext));
    if (path.empty())
        return;
    if (ext == "json") {
        writeFile(path, ed->backup());
        return;
    }
    Images images;
    if (ext == "zip" || ext == "html")
        images = collectImages(*library, ed->doc().value("nativeId", ""), ed->text());
    auto bytes = ext == "zip" ? bundleDocument(utf(name), ed->text(), images)
                              : exportDocument(ext, title, ed->text(), images, zh ? "zh" : "en");
    writeFile(path, bytes);
    [self feedback:T("已导出", "Exported")];
}
- (void)act:(NSString *)command value:(NSString *)arg {
    const string previousId = ed->state.at("id");
    try {
        [self execute:command value:arg ?: @""];
    } catch (const std::exception &error) {
        string code = error.what();
        // A file operation may succeed before the workspace flush fails.
        // Never leave controls bound to a different note's buffer.
        bool mismatch = previousId != ed->state.at("id") ||
                        (mode == Split && ![source.string isEqual:ns(ed->text())]);
        if (mismatch || code == "write") {
            [renderTimer invalidate];
            editing = false;
            ed->endTyping();
            [inlineText removeFromSuperview];
            storageError = true;
            [self refresh];
            [self feedback:T("工作区写入失败，请检查磁盘或另存为",
                             "Workspace not saved. Check storage or use Save As.")];
            if (!testing || expectStoreFailure)
                return;
        }
        if (testing) {
            fprintf(stderr, "Command %s failed: %s\n", command.UTF8String, error.what());
            exit(8);
        }
        if (code == "changed") {
            if ([self confirm:T("磁盘上的文件已更改", "File changed on disk")
                    description:T("为了保留磁盘上的修改，可以将当前草稿另存为副本。",
                                  "Save a copy to keep the edits on disk intact.")
                         button:T("另存为…", "Save As…")])
                [self act:@"saveAs" value:@""];
        } else if (code == "too-large")
            [self feedback:T("文件过大", "File too large")];
        else if (code == "missing")
            [self feedback:T("文件不存在", "File not found")];
        else if (code == "pdf")
            [self feedback:T("无法提取 PDF 文字层", "Unable to extract PDF text")];
        else if (code == "empty")
            [self feedback:T("未找到支持的文档", "No supported documents")];
        else if (code == "duplicate")
            [self feedback:T("名称已存在", "Name already exists")];
        else if (code == "trash")
            [self feedback:T("移入废纸篓失败", "Could not move file to Trash")];
        else
            [self feedback:T("操作失败，请检查格式、文件路径和权限",
                             "Check file format, location and permissions")];
    }
}
- (void)execute:(NSString *)op value:(NSString *)arg {
    auto &s = ed->state;
    const string a = utf(op), v = utf(arg);
    string current = s.value("id", "");
    auto &d = ed->doc();
    if (a == "undo" || a == "redo") {
        if (mode == Read || !(a == "undo" ? ed->canUndo() : ed->canRedo()))
            return;
        [self applySelection:a == "undo" ? ed->undo() : ed->redo()];
        return;
    }
    if ([@[ @"bold", @"italic", @"strike", @"link", @"code", @"math", @"heading", @"list", @"quote" ]
            containsObject:op]) {
        if (mode == Read)
            return;
        auto selection = [self selection];
        [self applySelection:ed->format(a, selection, mode == Live && !editing)];
        return;
    }
    if (a == "copyCode") {
        if (arg.integerValue >= 0 && (size_t)arg.integerValue < blocks.size()) {
            [NSPasteboard.generalPasteboard clearContents];
            [NSPasteboard.generalPasteboard setString:ns(blocks[arg.integerValue].plain())
                                              forType:NSPasteboardTypeString];
            [self feedback:T("已复制", "Copied")];
        }
        return;
    }
    if (a == "jump") {
        [self jump:arg.integerValue];
        return;
    }
    if (a == "finish") {
        [self finishBlock];
        return;
    }
    if (a == "img" || a == "imageFile") {
        if (mode == Read)
            return;
        auto file = a == "img" ? pick("ocr", {}) : fs::u8path(v);
        if (!file.empty()) {
            auto data = readFile(file, 16u << 20);
            [self paste:[NSData dataWithBytes:data.data() length:data.size()]
                    ext:ns(file.extension().u8string())];
        }
        return;
    }
    if ([@[
            @"commands", @"more", @"language", @"search", @"recent", @"local", @"convert", @"versions",
            @"speech", @"prefs"
        ] containsObject:op]) {
        [self dialog:op];
        return;
    }
    if (a == "export" || a == "print" || a == "zip" || a == "backup") {
        [self export:a == "export" ? arg : a == "print" ? @"pdf" : a == "backup" ? @"json" : @"zip"];
        return;
    }
    if (a == "ocr" || a == "transcribe") {
        auto file = pick(a == "ocr" ? "ocr" : "speech", {});
        if (file.empty())
            return;
        auto url = [NSURL fileURLWithPath:ns(file.u8string())];
        if (a == "ocr")
            [self recognize:url seq:0];
        else
            [self transcribe:url seq:0 tag:arg];
        return;
    }
    if (a == "save" || a == "saveAs") {
        if (ed->save(a == "saveAs")) {
            [self feedback:T("已保存", "Saved")];
            [self buildHeader];
            [self buildShelf];
        }
        return;
    }
    if (a == "live" || a == "split" || a == "read") {
        auto selection = [self selection];
        [self finishBlock];
        mode = a == "live" ? Live : a == "split" ? Split : Read;
        [self refresh];
        if (mode == Split) {
            [window makeFirstResponder:source];
            auto r = chars(ed->text(), selection);
            [source setSelectedRange:r];
            [self scrollChanged:[NSNotification notificationWithName:NSViewBoundsDidChangeNotification
                                                              object:reader.contentView]];
        } else
            [window makeFirstResponder:preview];
        return;
    }
    if (a == "renameFolder" || a == "createFolder") {
        [self beginFolderEdit:arg creating:a == "createFolder"];
        return;
    }
    if (a == "deleteFolder") {
        NSString *question =
            [NSString stringWithFormat:T("删除目录「%@」？", "Delete folder “%@”?"), arg];
        if ([self confirm:question
                description:T("文档和子目录将移到上一级。磁盘上的文件不会改变。",
                              "Documents and subfolders will move up one level. Files on disk will stay "
                              "in place.")
                     button:T("删除目录", "Delete folder")]) {
            try {
                ed->deleteFolder(v);
                [self rebuildWorkspaceShowing:@"tree" identifier:arg.stringByDeletingLastPathComponent];
            } catch (const std::exception &error) {
                [self folderError:error];
            }
        }
        return;
    }
    if (a == "workspaceCollapsed" || a == "other" || a == "tree") {
        if (a == "tree") {
            auto &closed = s["closed"];
            auto it = std::find(closed.begin(), closed.end(), v);
            if (it == closed.end())
                closed.push_back(v);
            else
                closed.erase(it);
        } else {
            auto key = a == "other" ? "showOther" : a;
            s[key] = !s.value(key, false);
        }
        [self buildShelf];
        [self saveSoon];
        return;
    }
    if (a == "aside")
        collapsed = !collapsed;
    else if (a == "outline")
        outlineOpen = !outlineOpen;
    else if (a == "focus")
        focus = !focus;
    else if (a == "typewriter") {
        typewriter = !typewriter;
        [self feedback:typewriter ? T("打字机滚动已开启", "Typewriter on")
                                  : T("打字机滚动已关闭", "Typewriter off")];
    } else if (a == "sync")
        s["sync"] = !s.value("sync", true);
    else if (a == "theme")
        s["appearance"] = paint.dark ? "light" : "dark";
    else if (a == "lang")
        s["lang"] = v;
    else if (a == "plus" || a == "minus" || a == "reset")
        s["zoom"] =
            a == "reset" ? 100 : std::clamp(s.value("zoom", 100) + (a == "plus" ? 10 : -10), 60, 240);
    else if (a == "clear")
        s["recent"] = Json::array();
    else if (a == "snapshot") {
        ed->snapshot();
        [self dialog:@"versions"];
        return;
    } else if (a == "importFont") {
        auto file = pick("font", {});
        if (file.empty())
            return;
        auto data = readFile(file, 40u << 20);
        auto name = registerFace(data);
        if (!name)
            throw std::runtime_error("format");
        auto key = library->execute({{"op", "storeFont"}, {"data", base64(data)}}, "");
        fontAliases[name] = name;
        s["typefaces"].push_back({{"name", utf(name)}, {"key", key}});
        s["body"] = utf(name);
    } else {
        [self finishBlock];
        if (a == "select")
            ed->select(v);
        else if (a == "open" || a == "openFolder")
            ed->browse(a == "openFolder");
        else if (a == "openURL")
            ed->open(fs::u8path(v));
        else if (a == "dropFile") {
            Path file = fs::u8path(v);
            auto ext = arg.pathExtension.lowercaseString;
            if ([@[ @"md", @"mdx", @"markdown", @"mdown", @"txt" ] containsObject:ext]) {
                auto bytes = readFile(file, 8u << 20);
                NSString *body = ns(bytes);
                if ((!body.length && !bytes.empty()) || bytes.find('\0') != string::npos)
                    throw std::runtime_error("format");
                ed->create(file.filename().u8string(),
                           utf([[body stringByReplacingOccurrencesOfString:@"\r\n" withString:@"\n"]
                               stringByReplacingOccurrencesOfString:@"\r"
                                                         withString:@"\n"]));
            } else
                [self importFile:file];
        } else if (a == "new" || a == "create") {
            if (![self newNote:a == "create" ? arg : @""])
                return;
            mode = Live;
        } else if (a == "captured")
            ed->create("", v);
        else if (a == "rename") {
            NSString *name = [self prompt:T("重命名副本", "Rename copy") defaultText:leaf(d)];
            if (!name.length)
                return;
            ed->rename(utf(name));
        } else if (a == "reload") {
            if (![self confirm:T("从磁盘重新载入？", "Reload from disk?")
                    description:T("当前草稿将保留为快照。", "A snapshot of the draft will be kept.")
                         button:T("重新载入", "Reload")])
                return;
            ed->reload();
        } else if (a == "removeDoc" || a == "trashDoc") {
            bool trash = a == "trashDoc";
            for (const auto &file : s["docs"])
                if (file["id"] == v) {
                    NSString *warning =
                        trash ? T("确认后将再次核对源文件路径，并移到废纸篓。",
                                  "The next dialog will confirm the original path before moving it to "
                                  "Trash.")
                              : T("磁盘上的源文件会保留。", "The original on disk will be kept.");
                    NSString *body =
                        [NSString stringWithFormat:
                                      @"%@\n%@\n%@", value(file, "path"),
                                      T("将移除本地副本、未保存的更改和历史记录。",
                                        "The local draft, unsaved edits and history will be removed."),
                                      warning];
                    if (![self confirm:trash ? T("删除源文件？", "Delete original?")
                                             : T("从工作区移除？", "Remove from workspace?")
                            description:body
                                 button:trash ? T("继续", "Continue") : T("移除", "Remove")])
                        return;
                    break;
                }
            ed->remove(v, trash);
        } else if (a == "restore")
            ed->restore(arg.integerValue);
        else if (a == "recover") {
            auto file = pick("recover", {});
            if (file.empty())
                return;
            ed->recover(readFile(file, 240u << 20));
        } else if (a == "import") {
            NSOpenPanel *p = NSOpenPanel.openPanel;
            NSMutableArray *types = [NSMutableArray array];
            for (NSString *ext in [arg componentsSeparatedByString:@","]) {
                auto t = [UTType typeWithFilenameExtension:ext];
                if (t)
                    [types addObject:t];
            }
            if (types.count)
                p.allowedContentTypes = types;
            if ([p runModal] != NSModalResponseOK)
                return;
            [self importFile:fs::u8path(p.URL.fileSystemRepresentation)];
        } else
            return;
    }
    [self refresh];
    [self saveSoon];
    if (s["id"] != current) {
        [preview scrollPoint:NSZeroPoint];
        [source scrollPoint:NSZeroPoint];
        [source setSelectedRange:NSMakeRange(0, 0)];
        if (a == "new" || a == "create")
            [self startBlock:blocks.size()];
    }
}
