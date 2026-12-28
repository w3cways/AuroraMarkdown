- (NSFont *)font:(const char *)role size:(double)size bold:(BOOL)bold {
    NSString *family = value(ed->state, role);
    NSFont *font = family.length ? [NSFont fontWithName:fontAliases[family] ?: family size:size] : nil;
    if (!font && family.length)
        font = [NSFontManager.sharedFontManager fontWithFamily:fontAliases[family] ?: family
                                                        traits:0
                                                        weight:5
                                                          size:size];
    if (!font)
        font = strcmp(role, "code") == 0
                   ? [NSFont monospacedSystemFontOfSize:size weight:NSFontWeightRegular]
                   : sys(size);
    return bold ? [NSFontManager.sharedFontManager convertFont:font toHaveTrait:NSBoldFontMask] : font;
}
- (NSImage *)picture:(const string &)path {
    string key = ed->doc().value("nativeId", "");
    if (key.empty())
        return nil;
    NSString *token = ns(key + "/" + path);
    if (auto image = [pictures objectForKey:token])
        return image;
    try {
        string raw = library->execute({{"op", "image"}, {"name", path}, {"key", key}}, "").get<string>();
        NSData *data = [[NSData alloc] initWithBase64EncodedString:ns(raw.substr(raw.find(',') + 1))
                                                           options:0];
        auto image = [[NSImage alloc] initWithData:data];
        if (image.size.width > 0 && image.size.height > 0 &&
            image.size.width * image.size.height <= 40000000) {
            [pictures setObject:image
                         forKey:token
                           cost:(NSUInteger)(image.size.width * image.size.height * 4)];
            return image;
        }
    } catch (...) {
    }
    return nil;
}
- (NSImage *)chart:(const Diagram &)g width:(double)available {
    int n = int(g.labels.size());
    if (!n || n > 32)
        return nil;
    std::vector<int> depth(n, 0);
    for (int k = 0; k < n; k++)
        for (auto [a, b] : g.edges) {
            if (a > b)
                std::swap(a, b);
            if (a != b)
                depth[b] = std::max(depth[b], depth[a] + 1);
        }
    int levels = 1 + *std::max_element(depth.begin(), depth.end());
    std::vector<int> count(levels), used(levels);
    for (int d : depth)
        ++count[d];
    int lanes = *std::max_element(count.begin(), count.end());
    bool vertical = g.vertical || available < levels * 90;
    int cols = vertical ? lanes : levels, rows = vertical ? levels : lanes;
    double width = MIN(available, cols * 218. - 64), height = rows * 94 - 24;
    if (width <= 0)
        return nil;
    double gap = cols <= 1 ? 0 : MIN(64., width * .3 / (cols - 1)),
           cw = (width - gap * (cols - 1)) / cols;
    std::vector<NSRect> boxes;
    for (int d : depth) {
        int idx = used[d]++;
        double cx = vertical ? (idx + .5) * width / count[d] : d * (cw + gap) + cw / 2;
        double cy = vertical ? d * 94 + 35 : (idx + .5) * height / count[d];
        boxes.push_back(rect(cx - cw / 2, cy - 27, cw, 54));
    }
    NSImage *image = [[NSImage alloc] initWithSize:NSMakeSize(width, height)];
    [image lockFocusFlipped:YES];
    size_t edgeIndex = 0;
    for (auto [a, b] : g.edges) {
        NSRect u = boxes[a], v = boxes[b];
        double dir = (vertical ? NSMidY(u) > NSMidY(v) : NSMidX(u) > NSMidX(v)) ? -1 : 1;
        auto p = NSMakePoint(NSMidX(u) + (vertical ? 0 : dir * cw / 2),
                             NSMidY(u) + (vertical ? dir * 27 : 0));
        auto q = NSMakePoint(NSMidX(v) - (vertical ? 0 : dir * cw / 2),
                             NSMidY(v) - (vertical ? dir * 27 : 0));
        NSBezierPath *line = [NSBezierPath bezierPath];
        [line moveToPoint:p];
        [line
             curveToPoint:q
            controlPoint1:NSMakePoint(vertical ? p.x : (p.x + q.x) / 2, vertical ? (p.y + q.y) / 2 : p.y)
            controlPoint2:NSMakePoint(vertical ? q.x : (p.x + q.x) / 2,
                                      vertical ? (p.y + q.y) / 2 : q.y)];
        [paint.accent setStroke];
        line.lineWidth = 1.3;
        [line stroke];
        auto tip = [NSBezierPath bezierPath];
        [tip moveToPoint:q];
        for (double sign : {-1., 1.})
            [tip lineToPoint:NSMakePoint(q.x - (vertical ? sign * 4 : dir * 8),
                                         q.y - (vertical ? dir * 8 : sign * 4))];
        [paint.accent setFill];
        [tip fill];
        if (edgeIndex < g.edgeLabels.size() && !g.edgeLabels[edgeIndex].empty()) {
            auto tag = ns(g.edgeLabels[edgeIndex]);
            double width =
                MIN(110., [tag sizeWithAttributes:@{NSFontAttributeName : sys(12)}].width + 8);
            auto r = rect((p.x + q.x - width) / 2, (p.y + q.y) / 2 - 10, width, 20);
            fillShape(r, paint.bg, 4);
            label(tag, r, sys(12), paint.fg, NSTextAlignmentCenter);
        }
        ++edgeIndex;
    }
    for (int i = 0; i < n; i++) {
        NSColor *color =
            paint.aurora ? @[ rgb("16b499"), rgb("19adf2"), rgb("8d5ef5") ][i % 3] : paint.accent;
        fillShape(boxes[i], mix(paint.bg, color, .16), 5);
        strokeShape(boxes[i], color, 5);
        label(ns(g.labels[i]), NSInsetRect(boxes[i], 4, 0), sys(MIN(17., MAX(11., cw / 9))), paint.fg,
              NSTextAlignmentCenter);
    }
    [image unlockFocus];
    return image;
}
- (NSImage *)diagram:(const Block &)block width:(double)width {
    auto markup = block.plain();
    auto graph = flowchart(markup);
    if (!graph.labels.empty())
        return [self chart:graph width:width];
    auto native = chart(markup, width);
    if (native.shapes.empty() || native.height <= 0 || native.height > 5200 || width < 2)
        return nil;
    NSArray<NSColor *> *palette =
        @[ rgb("16b499"), rgb("19adf2"), rgb("8d5ef5"), rgb("f3994b"), rgb("dd6287"), rgb("4bb45f") ];
    NSImage *image = [[NSImage alloc] initWithSize:NSMakeSize(width, native.height)];
    [image lockFocusFlipped:YES];
    double angle = -90;
    for (auto &v : native.shapes) {
        NSColor *ink = v.color == -1 ? paint.fg
                       : v.color < 0 ? paint.muted
                                     : palette[v.color % palette.count];
        if (v.type == "text") {
            label(ns(v.text), rect(v.x, v.y, v.w, v.h), sys(14), ink, NSTextAlignmentCenter);
        } else if (v.type == "box") {
            auto r = rect(v.x, v.y, v.w, v.h);
            fillShape(r, mix(paint.bg, ink, .16), 5);
            strokeShape(r, ink, 5);
        } else if (v.type == "slice") {
            NSPoint center = NSMakePoint(v.x, v.y);
            auto segment = [NSBezierPath bezierPath];
            [segment moveToPoint:center];
            [segment appendBezierPathWithArcWithCenter:center
                                                radius:v.w
                                            startAngle:angle
                                              endAngle:angle + v.h
                                             clockwise:NO];
            [segment closePath];
            [ink setFill];
            [segment fill];
            [paint.bg setStroke];
            [segment stroke];
            angle += v.h;
        } else {
            auto path = [NSBezierPath bezierPath];
            if (v.type == "dash") {
                CGFloat pat[] = {4, 4};
                [path setLineDash:pat count:2 phase:0];
            }
            [path moveToPoint:NSMakePoint(v.x, v.y)];
            [path lineToPoint:NSMakePoint(v.x + v.w, v.y + v.h)];
            path.lineWidth = 1.5;
            [ink setStroke];
            [path stroke];
        }
    }
    [image unlockFocus];
    return image;
}
- (void)highlightSource {
    if (mode != Split || source.hasMarkedText)
        return;
    NSLayoutManager *lm = source.layoutManager;
    [lm removeTemporaryAttribute:NSForegroundColorAttributeName
               forCharacterRange:NSMakeRange(0, source.string.length)];
    NSColor *inlineColor = rgb(paint.dark ? "ce9eed" : "8244a7");
    static NSRegularExpression *inlineStyle = [NSRegularExpression
        regularExpressionWithPattern:@"(\\*\\*[^*\\n]+\\*\\*|\\[\\[[^\\]\\n]+\\]\\]|\x60[^\x60\\n]+\x60)"
                             options:0
                               error:nil];
    [inlineStyle enumerateMatchesInString:source.string
                                  options:0
                                    range:NSMakeRange(0, source.string.length)
                               usingBlock:^(NSTextCheckingResult *hit, NSMatchingFlags, BOOL *) {
                                   if (hit)
                                       [lm addTemporaryAttribute:NSForegroundColorAttributeName
                                                           value:inlineColor
                                               forCharacterRange:hit.range];
                               }];
    NSUInteger pos = 0;
    size_t byte = 0;
    const auto &s = ed->text();
    for (auto &b : blocks) {
        if (b.type != "heading" && b.type != "code" && b.type != "quote" && b.type != "diagram" &&
            b.type != "math")
            continue;
        pos += ns(s.substr(byte, b.start - byte)).length;
        auto len = ns(s.substr(b.start, b.end - b.start)).length;
        if (pos + len > source.string.length)
            return;
        [lm addTemporaryAttribute:NSForegroundColorAttributeName
                            value:b.type == "heading" ? paint.accent
                                  : b.type == "quote" ? paint.muted
                                                      : rgb(paint.dark ? "bc9afa" : "7650a5")
                forCharacterRange:NSMakeRange(pos, len)];
        if (b.type == "code" || b.type == "diagram") {
            auto first = [source.string lineRangeForRange:NSMakeRange(pos, 0)];
            auto last = [source.string lineRangeForRange:NSMakeRange(pos + (len ? len - 1 : 0), 0)];
            [lm addTemporaryAttribute:NSForegroundColorAttributeName
                                value:paint.accent
                    forCharacterRange:first];
            if (first.location != last.location)
                [lm addTemporaryAttribute:NSForegroundColorAttributeName
                                    value:paint.accent
                        forCharacterRange:last];
        }
        byte = b.end;
        pos += len;
    }
}
- (void)render {
    [renderTimer invalidate];
    auto &s = ed->state;
    blocks = markdown(ed->text());
    ranges.clear();
    auto saved = reader.contentView.bounds.origin;
    bool oldSync = syncing;
    syncing = true;
    double scale = std::clamp(s.value("zoom", 100), 60, 240) / 100.;
    double pt = std::clamp(s.value("size", 18.), 13., 30.) * scale;
    double space = std::clamp(s.value("spacing", 14.), 0., 42.) * scale;
    double leading = std::clamp(s.value("leading", 1.76), 1.2, 2.4);
    double W = reader.contentSize.width;
    double pad = MAX(mode == Split ? 24. : 42.,
                     (W - std::clamp(s.value("width", 825.), 440., 1200.) * scale) / 2);
    double bodyWidth = MAX(50., W - 2 * pad - 2);
    preview.textContainerInset = NSMakeSize(pad, 40);
    [preview setFrameSize:NSMakeSize(W, reader.contentSize.height)];
    preview.textContainer.containerSize = NSMakeSize(bodyWidth, CGFLOAT_MAX);
    preview.linkTextAttributes =
        @{NSForegroundColorAttributeName : paint.accent,
          NSUnderlineStyleAttributeName : @1};
    auto mono = [self font:"code" size:MAX(12., pt * .91) bold:NO];
    if (mode == Split) {
        if (!source.hasMarkedText && ![source.font isEqual:mono])
            source.font = mono;
        source.minSize = NSMakeSize(0, sourceScroll.contentSize.height);
        source.textContainer.containerSize =
            NSMakeSize(MAX(40., sourceScroll.contentSize.width - 44), CGFLOAT_MAX);
        if (!source.hasMarkedText) {
            NSMutableParagraphStyle *ss = [NSMutableParagraphStyle new];
            ss.lineSpacing = MAX(1., pt * (leading - 1.25));
            source.defaultParagraphStyle = ss;
            [source.textStorage addAttribute:NSParagraphStyleAttributeName
                                       value:ss
                                       range:NSMakeRange(0, source.string.length)];
        }
        [self highlightSource];
    }
    NSMutableAttributedString *out = [NSMutableAttributedString new];
    auto append = [&](NSString *text, NSFont *f, NSColor *c, NSParagraphStyle *p) {
        [out appendAttributedString:[[NSAttributedString alloc]
                                        initWithString:text
                                            attributes:@{
                                                NSFontAttributeName : f,
                                                NSForegroundColorAttributeName : c,
                                                NSParagraphStyleAttributeName : [p copy]
                                            }]];
    };
    auto picture = [&](NSImage *pic, NSParagraphStyle *p) {
        auto a = [NSTextAttachment new];
        a.image = pic;
        double factor = MIN(1., bodyWidth / MAX(1., pic.size.width));
        a.bounds = NSMakeRect(0, 0, pic.size.width * factor, pic.size.height * factor);
        NSMutableAttributedString *t =
            [NSMutableAttributedString attributedStringWithAttachment:a].mutableCopy;
        [t addAttribute:NSParagraphStyleAttributeName value:p range:NSMakeRange(0, 1)];
        [out appendAttributedString:t];
    };
    bool showField = mode == Live && editing;
    double editHeight = 48;
    NSUInteger placeholder = NSNotFound;
    if (showField) {
        if (!inlineText.hasMarkedText && ![inlineText.font isEqual:mono])
            inlineText.font = mono;
        [inlineText setFrameSize:NSMakeSize(bodyWidth, MAX(42., NSHeight(inlineText.frame)))];
        inlineText.textContainer.containerSize = NSMakeSize(MAX(1., bodyWidth - 24), CGFLOAT_MAX);
        [inlineText.layoutManager ensureLayoutForTextContainer:inlineText.textContainer];
        editHeight = MAX(48., ceil(NSHeight([inlineText.layoutManager
                                  usedRectForTextContainer:inlineText.textContainer])) +
                                  28);
    }
    auto addEditor = [&] {
        placeholder = out.length;
        auto ps = [NSMutableParagraphStyle new];
        ps.minimumLineHeight = editHeight;
        ps.maximumLineHeight = editHeight;
        ps.paragraphSpacing = 10;
        append(@"\n", sys(12), paint.fg, ps);
    };
    auto body = [self font:"body" size:pt bold:NO];
    std::vector<size_t> samples;
    for (auto &b : blocks)
        @autoreleasepool {
            if (showField && placeholder == NSNotFound && active.start <= b.end)
                addEditor();
            NSUInteger start = out.length;
            auto p = [NSMutableParagraphStyle new];
            bool code = b.type == "code", heading = b.type == "heading", quote = b.type == "quote";
            double size = heading ? pt * (b.level == 1   ? 2.02
                                          : b.level == 2 ? 1.45
                                          : b.level == 3 ? 1.22
                                                         : 1.08)
                                  : pt;
            auto font = heading ? [self font:"heading" size:size bold:YES] : code ? mono : body;
            p.minimumLineHeight = ceil(heading ? size * 1.32 : code ? pt * 1.44 : pt * leading);
            p.paragraphSpacing = space;
            p.paragraphSpacingBefore = heading && start ? 6 : 0;
            if (b.type == "paragraph")
                p.firstLineHeadIndent = std::clamp(s.value("indent", 0.), 0., 4.) * pt;
            if (quote) {
                p.firstLineHeadIndent = 20;
                p.headIndent = 20;
            }
            if (b.type == "math" || b.type == "diagram")
                p.alignment = NSTextAlignmentCenter;
            NSImage *graph = b.type == "diagram" ? [self diagram:b width:bodyWidth - 12] : nil;
            if (graph) {
                p.paragraphSpacingBefore = 7;
                picture(graph, p);
            } else {
                if (code) {
                    samples.push_back(ranges.size());
                    p.headIndent = p.firstLineHeadIndent = 18;
                    p.tailIndent = -16;
                    p.paragraphSpacingBefore = 9;
                    p.paragraphSpacing = 2;
                    auto title = b.language == "javascript" ? @"JavaScript"
                                 : b.language.empty()       ? @"Text"
                                                            : ns(b.language);
                    append([title stringByAppendingString:@"\n"], sys(12 *scale), paint.muted, p);
                    p.paragraphSpacingBefore = 0;
                    p.paragraphSpacing = 0;
                }
                NSTextTable *table = nil;
                int row = -1, col = -1;
                if (b.type == "table" && b.columns > 0) {
                    table = [NSTextTable new];
                    table.numberOfColumns = b.columns;
                    table.layoutAlgorithm = NSTextTableFixedLayoutAlgorithm;
                    table.collapsesBorders = YES;
                    [table setContentWidth:100 type:NSTextBlockPercentageValueType];
                }
                for (const Run &run : b.runs) {
                    if (table && (run.column != col || run.row != row)) {
                        if (row >= 0)
                            append(@"\n", body, paint.fg, p);
                        row = run.row;
                        col = run.column;
                        NSTextTableBlock *cell = [[NSTextTableBlock alloc] initWithTable:table
                                                                             startingRow:row
                                                                                 rowSpan:1
                                                                          startingColumn:col
                                                                              columnSpan:1];
                        [cell setWidth:1 type:NSTextBlockAbsoluteValueType forLayer:NSTextBlockBorder];
                        [cell setBorderColor:paint.line];
                        [cell setWidth:7 type:NSTextBlockAbsoluteValueType forLayer:NSTextBlockPadding];
                        [cell setContentWidth:100. / b.columns type:NSTextBlockPercentageValueType];
                        if (!row)
                            cell.backgroundColor = paint.soft;
                        p = [NSMutableParagraphStyle new];
                        p.textBlocks = @[ cell ];
                    }
                    auto f = font;
                    if (run.code)
                        f = mono;
                    if (run.math)
                        f = [NSFont fontWithName:@"TimesNewRomanPS-ItalicMT"
                                            size:pt * (b.type == "math" ? 1.45 : 1.1)]
                                ?: body;
                    if (run.bold)
                        f = [NSFontManager.sharedFontManager convertFont:f toHaveTrait:NSBoldFontMask];
                    NSColor *c = quote || b.type == "rule" ? paint.muted : paint.fg;
                    if (run.token == "keyword" || run.token == "number")
                        c = rgb(paint.dark ? "88befb" : "1964aa");
                    if (run.token == "function")
                        c = rgb(paint.dark ? "d5a6ef" : "8e4eac");
                    if (run.token == "string" || run.code)
                        c = paint.accent;
                    if (run.token == "comment")
                        c = paint.muted;
                    NSString *text = ns(run.text);
                    if (!run.image.empty()) {
                        NSImage *pic = [self picture:run.image];
                        if (pic) {
                            picture(pic, p);
                            continue;
                        }
                        text = [@"▧ " stringByAppendingString:text.length ? text : ns(run.image)];
                    }
                    NSMutableDictionary *attrs = [@{
                        NSFontAttributeName : f,
                        NSForegroundColorAttributeName : c,
                        NSParagraphStyleAttributeName : [p copy]
                    } mutableCopy];
                    if (run.italic)
                        attrs[NSObliquenessAttributeName] = @.18;
                    if (run.strike)
                        attrs[NSStrikethroughStyleAttributeName] = @1;
                    if (run.code)
                        attrs[NSBackgroundColorAttributeName] = paint.soft;
                    if (!run.link.empty()) {
                        attrs[NSLinkAttributeName] = ns(run.link);
                        attrs[NSForegroundColorAttributeName] = paint.accent;
                    }
                    [out appendAttributedString:[[NSAttributedString alloc] initWithString:text
                                                                                attributes:attrs]];
                }
                if (table) {
                    append(@"\n", body, paint.fg, p);
                    p = [NSMutableParagraphStyle new];
                    font = sys(3);
                }
            }
            if (code) {
                p = [p mutableCopy];
                p.paragraphSpacing = space + 18;
            }
            append(@"\n", font, paint.fg, p);
            // Apply block spacing also to the first text run of the closing paragraph.
            if (code) {
                auto last = [out.string paragraphRangeForRange:NSMakeRange(out.length - 1, 0)];
                [out addAttribute:NSParagraphStyleAttributeName value:p range:last];
            }
            ranges.push_back(NSMakeRange(start, out.length - start));
        }
    if (showField && placeholder == NSNotFound)
        addEditor();
    preview.codeFrames = [NSMutableArray array];
    preview.codeFill = paint.soft;
    preview.codeLine = paint.line;
    for (NSView *v in preview.subviews.copy)
        if ([v isKindOfClass:Tool.class])
            [v removeFromSuperview];
    [preview.textStorage setAttributedString:out];
    [preview.layoutManager ensureLayoutForTextContainer:preview.textContainer];
    auto area = [&](NSRange r) {
        auto glyphs = [preview.layoutManager glyphRangeForCharacterRange:r actualCharacterRange:nil];
        auto box = [preview.layoutManager boundingRectForGlyphRange:glyphs
                                                    inTextContainer:preview.textContainer];
        return NSOffsetRect(box, preview.textContainerOrigin.x, preview.textContainerOrigin.y);
    };
    for (size_t i : samples) {
        auto r = area(ranges[i]);
        r.origin.x = pad;
        r.size.width = bodyWidth;
        r.origin.y -= 6;
        r.size.height += 15;
        [preview.codeFrames addObject:[NSValue valueWithRect:r]];
        auto copy = [self tool:preview
                         frame:rect(NSMaxX(r) - 43, NSMinY(r) + 3, 31, 29)
                            op:@"copyCode"
                          icon:@"Copy"
                         label:nil];
        copy.arg = ns(std::to_string(i));
        copy.iconSize = 15;
        copy.ink = paint.muted;
        copy.toolTip = T("复制", "Copy");
    }
    if (showField) {
        auto r = area(NSMakeRange(placeholder, 1));
        inlineText.frame = rect(pad, r.origin.y, bodyWidth, editHeight);
        if (!inlineText.superview)
            [preview addSubview:inlineText];
    } else
        [inlineText removeFromSuperview];
    auto used = [preview.layoutManager usedRectForTextContainer:preview.textContainer];
    [preview setFrameSize:NSMakeSize(W, MAX(reader.contentSize.height, ceil(NSMaxY(used)) + 115))];
    [preview scrollPoint:saved];
    preview.needsDisplay = YES;
    if (outlineOpen) {
        double w = outlineScroll.contentSize.width, y = 12;
        auto old = outlineScroll.contentView.bounds.origin;
        outline.subviews = @[];
        for (size_t i = 0; i < blocks.size(); ++i)
            if (blocks[i].type == "heading") {
                auto &b = blocks[i];
                auto x = 6 + b.level * 8;
                Tool *v = [self tool:outline
                               frame:rect(x, y, w - x - 7, 32)
                                  op:@"jump"
                                icon:nil
                               label:ns(b.plain())];
                v.arg = ns(std::to_string(i));
                v.alignLeft = YES;
                v.font = sys(13, b.level == 1 ? NSFontWeightBold : NSFontWeightRegular);
                y += 33;
            }
        outline.frame = rect(0, 0, w, MAX(y, outlineScroll.contentSize.height));
        [outline scrollPoint:old];
    }
    syncing = oldSync;
}
- (void)finishBlock {
    ed->endTyping();
    if (!editing) {
        if (renderTimer.valid)
            [self render];
        return;
    }
    editing = false;
    [window makeFirstResponder:preview];
    [inlineText removeFromSuperview];
    [self render];
}
- (void)startBlock:(size_t)idx {
    if (mode != Live)
        return;
    if (renderTimer.valid)
        [self render];
    size_t a = ed->text().size(), z = a;
    if (idx < blocks.size()) {
        a = blocks[idx].start;
        z = blocks[idx].end;
    }
    if (a > z || z > ed->text().size()) {
        [self render];
        return;
    }
    ed->endTyping();
    editing = true;
    active = {a, z};
    changing = true;
    inlineText.string = ns(ed->text().substr(a, z - a));
    [self render];
    [window makeFirstResponder:inlineText];
    [inlineText setSelectedRange:NSMakeRange(inlineText.string.length, 0)];
    changing = false;
    [preview scrollRectToVisible:NSInsetRect(inlineText.frame, 0, -8)];
}
- (void)clicked:(NSUInteger)index {
    if (mode != Live)
        return;
    if (renderTimer.valid) {
        [self render];
        return;
    }
    if (index >= preview.string.length) {
        if (editing)
            [self finishBlock];
        else
            [self startBlock:blocks.size()];
        return;
    }
    for (size_t i = 0; i < ranges.size(); i++)
        if (NSLocationInRange(index, ranges[i])) {
            [self startBlock:i];
            return;
        }
    [self finishBlock];
}
- (void)jump:(size_t)i {
    if (i >= ranges.size())
        return;
    auto g = [preview.layoutManager glyphRangeForCharacterRange:ranges[i] actualCharacterRange:nil];
    auto r = [preview.layoutManager boundingRectForGlyphRange:g inTextContainer:preview.textContainer];
    [preview scrollPoint:NSMakePoint(0, MAX(0., NSMinY(r) + preview.textContainerOrigin.y - 20))];
}
- (BOOL)textView:(NSTextView *)v clickedOnLink:(id)link atIndex:(NSUInteger)i {
    if (![link isKindOfClass:NSString.class])
        return YES;
    NSString *key = link;
    if ([key hasPrefix:@"[["] && [key hasSuffix:@"]]"] && key.length >= 4) {
        NSString *name = [key substringWithRange:NSMakeRange(2, key.length - 4)];
        auto id = ed->findNote(utf(name));
        [self act:id.empty() ? @"create" : @"select" value:id.empty() ? name : ns(id)];
    } else if ([key hasPrefix:@"#"]) {
        auto slug = [](NSString *v) {
            return [v.lowercaseString stringByReplacingOccurrencesOfString:@" " withString:@"-"];
        };
        NSString *name = [key substringFromIndex:1];
        for (size_t j = 0; j < blocks.size(); j++)
            if (blocks[j].type == "heading" && [slug(ns(blocks[j].plain())) isEqual:slug(name)]) {
                [self jump:j];
                return YES;
            }
        string id = ed->findNote([name isEqual:@"实时预览"] ? "快速入门" : utf(name));
        if (!id.empty())
            [self act:@"select" value:ns(id)];
        else
            [self feedback:T("未找到目标标题", "Heading not found")];
    } else
        [self feedback:T("本地模式，外部链接未打开", "External link not opened in local mode")];
    return YES;
}
- (Selection)selection {
    if (mode == Split)
        return bytes(source.string, source.selectedRange);
    if (editing)
        return bytes(inlineText.string, inlineText.selectedRange, active.start);
    return {ed->text().size(), ed->text().size()};
}
- (void)applySelection:(Selection)selection {
    if (mode == Live) {
        if (editing)
            [self finishBlock];
        else
            [self render];
        size_t index = blocks.size();
        for (size_t i = 0; i < blocks.size(); i++)
            if (selection.start >= blocks[i].start && selection.start <= blocks[i].end) {
                index = i;
                break;
            }
        [self startBlock:index];
    } else if (mode == Split) {
        changing = true;
        source.string = ns(ed->text());
        changing = false;
        [self render];
    }
    NoteView *field = mode == Split ? source : inlineText;
    [window makeFirstResponder:field];
    auto range = chars(ed->text(), selection, mode == Live ? active.start : 0);
    if (NSMaxRange(range) <= field.string.length) {
        [field setSelectedRange:range];
        [field scrollRangeToVisible:range];
    }
    [self statusChanged];
    [self saveSoon];
}
- (BOOL)textView:(NSTextView *)v
    shouldChangeTextInRange:(NSRange)range
          replacementString:(NSString *)input {
    if (changing || v == preview)
        return YES;
    before = bytes(v.string, v.selectedRange, v == inlineText ? active.start : 0);
    editKind = v.hasMarkedText     ? "composition"
               : !input.length     ? (range.location < v.selectedRange.location ? "deleteContentBackward"
                                                                                : "deleteContentForward")
               : input.length <= 2 ? "insertText"
                                   : "";
    return YES;
}
- (void)textDidChange:(NSNotification *)notification {
    NoteView *v = notification.object;
    if (changing || v == preview || !(v == source ? mode == Split : editing))
        return;
    auto input = utf(v.string);
    size_t off = 0;
    if (v == inlineText && (active.start > active.end || active.end > ed->text().size())) {
        [self finishBlock];
        return;
    }
    try {
        if (v == inlineText) {
            off = active.start;
            string prefix;
            if (active.start == active.end && active.start == ed->text().size() && active.start &&
                (active.start < 2 || ed->text().substr(active.start - 2) != "\n\n"))
                prefix = "\n\n";
            off += prefix.size();
            input = ed->text().substr(0, active.start) + prefix + input + ed->text().substr(active.end);
        }
        Selection range = bytes(v.string, v.selectedRange, off);
        ed->edit(std::move(input), before, range, v.hasMarkedText ? "composition" : editKind);
        if (v == inlineText)
            active = {off, off + [v.string lengthOfBytesUsingEncoding:NSUTF8StringEncoding]};
        before = range;
    } catch (...) {
        [self feedback:T("输入过长或编码无效", "Text is too large or invalid")];
        changing = true;
        v.string = v == source ? ns(ed->text())
                               : ns(ed->text().substr(active.start, active.end - active.start));
        changing = false;
        return;
    }
    [self statusChanged];
    [self saveSoon];
    [renderTimer invalidate];
    renderTimer = [NSTimer
        scheduledTimerWithTimeInterval:editing ? .08 : .12
                               repeats:NO
                                 block:^(NSTimer *) {
                                     [self render];
                                     [self scrollChanged:
                                               [NSNotification
                                                   notificationWithName:NSViewBoundsDidChangeNotification
                                                                 object:self->sourceScroll.contentView]];
                                     if (self->typewriter) {
                                         NoteView *field =
                                             self->editing ? self->inlineText : self->source;
                                         auto r = [field firstRectForCharacterRange:field.selectedRange
                                                                        actualRange:nil];
                                         NSView *container =
                                             self->editing ? self->preview : self->source;
                                         auto pos = [container
                                             convertPoint:[self->window convertPointFromScreen:r.origin]
                                                 fromView:nil];
                                         [container
                                             scrollPoint:NSMakePoint(
                                                             0, MAX(0.,
                                                                    pos.y -
                                                                        NSHeight(container.visibleRect) /
                                                                            2))];
                                     }
                                 }];
}
- (void)paste:(NSData *)data ext:(NSString *)ext {
    if (mode == Read || !data)
        return;
    try {
        string text = ed->pasteImage(string((const char *)data.bytes, data.length), utf(ext));
        if (text.empty())
            return;
        auto r = [self selection];
        auto after = r.start + text.size();
        ed->edit(ed->text().substr(0, r.start) + text + ed->text().substr(r.end), r, {after, after});
        [self applySelection:Selection{after, after}];
        [self buildHeader];
        [self buildShelf];
    } catch (...) {
        [self
            feedback:T("无法保存图片，请先保存文档", "Could not save image. Save the document first.")];
    }
}
- (void)dropped:(NSArray<NSURL *> *)urls {
    for (NSURL *url in urls) {
        auto ext = url.pathExtension.lowercaseString;
        if ([@[ @"png", @"jpg", @"jpeg", @"webp", @"gif" ] containsObject:ext]) {
            if (mode != Read)
                [self act:@"imageFile" value:url.path];
        } else
            [self act:@"dropFile" value:url.path];
    }
}
