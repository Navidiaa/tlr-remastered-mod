#import "DmGuidePanel.h"
#import <UniformTypeIdentifiers/UniformTypeIdentifiers.h>
#import <CoreFoundation/CoreFoundation.h>

static NSString *const kGuidePosition = @"dm.guide.position";
static NSString *const kGuideName = @"dm.guide.name";
static const NSUInteger kGuideMaxBytes = 16 * 1024 * 1024;

@implementation DmGuidePanel {
    UIButton *_lock, *_open;
    UILabel *_title;
    BOOL _restoring;
    NSUInteger _position;
}
- (NSURL *)storedURL {
    NSURL *base = [NSFileManager.defaultManager URLsForDirectory:NSApplicationSupportDirectory inDomains:NSUserDomainMask].firstObject;
    return [[base URLByAppendingPathComponent:@"Guide" isDirectory:YES] URLByAppendingPathComponent:@"current.txt"];
}
- (instancetype)init {
    if (!(self = [super init])) return nil;
    _textView = [UITextView new];
    _textView.editable = NO; _textView.selectable = NO;
    _textView.backgroundColor = [UIColor colorWithWhite:0.055 alpha:1];
    _textView.textColor = [UIColor colorWithWhite:0.8 alpha:1];
    _textView.font = [UIFont systemFontOfSize:17];
    _textView.textContainerInset = UIEdgeInsetsMake(16, 16, 20, 16);
    _textView.contentInsetAdjustmentBehavior = UIScrollViewContentInsetAdjustmentNever;
    _textView.delegate = self;
    _textView.accessibilityIdentifier = @"guide.text";
    _toolbar = [UIView new]; _toolbar.backgroundColor = [UIColor colorWithWhite:0.11 alpha:1];
    _toolbar.accessibilityIdentifier = @"guide.toolbar";
    _title = [UILabel new]; _title.textColor = UIColor.lightGrayColor; _title.font = [UIFont systemFontOfSize:13];
    _title.lineBreakMode = NSLineBreakByTruncatingMiddle;
    [_toolbar addSubview:_title];
    _open = [UIButton buttonWithType:UIButtonTypeSystem];
    [_open setTitle:@"\u5bfc\u5165" forState:UIControlStateNormal];
    [_open addTarget:self action:@selector(openDocument) forControlEvents:UIControlEventTouchUpInside];
    _open.accessibilityIdentifier = @"guide.import";
    [_toolbar addSubview:_open];
    _lock = [UIButton buttonWithType:UIButtonTypeSystem];
    [_lock addTarget:self action:@selector(toggleReading) forControlEvents:UIControlEventTouchUpInside];
    _lock.accessibilityIdentifier = @"guide.lock";
    [_toolbar addSubview:_lock];
    _textView.text = [NSString stringWithContentsOfURL:self.storedURL encoding:NSUTF8StringEncoding error:NULL];
    if (!_textView.text.length) _textView.text = @"\u70b9\u51fb\u201c\u5bfc\u5165\u201d\u9009\u62e9 TXT \u6216 Markdown \u653b\u7565\u3002\n\n\u9501\u5b9a\u65f6\u64cd\u4f5c\u6e38\u620f\uff1b\u89e3\u9501\u540e\u53ef\u4e0a\u4e0b\u6ed1\u52a8\u9605\u8bfb\uff0c\u865a\u62df\u6309\u952e\u6682\u65f6\u505c\u7528\u3002";
    _position = [NSUserDefaults.standardUserDefaults integerForKey:kGuidePosition];
    [self setReading:NO];
    _textView.hidden = YES; _toolbar.hidden = YES;
    return self;
}
- (void)setReading:(BOOL)reading {
    reading = reading && _active;
    BOOL changed = _reading != reading;
    if (!reading) [self savePosition];
    _reading = reading;
    _textView.userInteractionEnabled = reading;
    // Keep programmatic scrolling available for restoring a locked document.
    // Cancelling momentum, rather than disabling scrolling, freezes the page at the current position.
    [_textView setContentOffset:_textView.contentOffset animated:NO];
    [_lock setTitle:reading ? @"\u9501\u5b9a\u653b\u7565" : @"\u89e3\u9501\u9605\u8bfb" forState:UIControlStateNormal];
    _lock.accessibilityValue = reading ? @"unlocked" : @"locked";
    _title.text = reading ? @"\u9605\u8bfb\u4e2d\uff1a\u89e6\u63a7\u5df2\u505c\u7528" : ([NSUserDefaults.standardUserDefaults stringForKey:kGuideName] ?: @"\u653b\u7565\uff08\u5df2\u9501\u5b9a\uff09");
    if (changed && self.readingChanged) self.readingChanged(reading);
}
- (void)toggleReading { [self setReading:!_reading]; }
- (void)arrangeInView:(UIView *)view frame:(CGRect)frame active:(BOOL)active {
    if (_active != active) {
        [self savePosition]; _active = active; [self setReading:NO];
    }
    _textView.hidden = !active; _toolbar.hidden = !active;
    if (!active) return;
    // The toolbar is separate so the gamepad can be drawn above the text, below the toolbar.
    _toolbar.frame = CGRectMake(frame.origin.x, frame.origin.y, frame.size.width, 44);
    CGRect text = frame; text.origin.y += 44; text.size.height = MAX(0, text.size.height - 44);
    if (!CGRectEqualToRect(_textView.frame, text)) {
        [self savePosition]; _textView.frame = text; [self restorePosition];
    }
    CGFloat w = frame.size.width;
    _open.frame = CGRectMake(MAX(0, w - 160), 0, 64, 44);
    _lock.frame = CGRectMake(MAX(0, w - 96), 0, 96, 44);
    _title.frame = CGRectMake(12, 0, MAX(0, w - 176), 44);
}
- (void)restorePosition {
    _restoring = YES;
    [_textView layoutIfNeeded];
    [_textView.layoutManager ensureLayoutForTextContainer:_textView.textContainer];
    NSUInteger position = MIN(_position, _textView.text.length);
    if (position) [_textView scrollRangeToVisible:NSMakeRange(position, 0)];
    else _textView.contentOffset = CGPointZero;
    _restoring = NO;
}
- (void)savePosition {
    if (_restoring || !_active || CGRectIsEmpty(_textView.bounds)) return;
    CGPoint point = CGPointMake(_textView.textContainerInset.left + 4, MAX(0, _textView.contentOffset.y) + _textView.textContainerInset.top + 4);
    UITextPosition *p = [_textView closestPositionToPoint:point];
    if (p) _position = [_textView offsetFromPosition:_textView.beginningOfDocument toPosition:p];
    [NSUserDefaults.standardUserDefaults setInteger:_position forKey:kGuidePosition];
}
- (void)scrollViewDidEndDecelerating:(UIScrollView *)scrollView { [self savePosition]; }
- (void)scrollViewDidEndDragging:(UIScrollView *)scrollView willDecelerate:(BOOL)decelerate { if (!decelerate) [self savePosition]; }
- (UIViewController *)presenter {
    UIViewController *vc = _toolbar.window.rootViewController;
    while (vc.presentedViewController) vc = vc.presentedViewController;
    return vc;
}
- (void)openDocument {
    [self setReading:NO];
    // Importing is a system modal; release latched keys even if already locked.
    if (self.readingChanged) self.readingChanged(NO);
    NSMutableArray *types = [NSMutableArray arrayWithObject:UTTypePlainText];
    UTType *markdown = [UTType typeWithFilenameExtension:@"md"];
    if (markdown) [types addObject:markdown];
    UIDocumentPickerViewController *picker = [[UIDocumentPickerViewController alloc] initForOpeningContentTypes:types asCopy:YES];
    picker.delegate = self; picker.allowsMultipleSelection = NO;
    [[self presenter] presentViewController:picker animated:YES completion:nil];
}
- (BOOL)importURL:(NSURL *)url error:(NSError **)error {
    NSNumber *size;
    if (![url getResourceValue:&size forKey:NSURLFileSizeKey error:error]) return NO;
    if (size.unsignedLongLongValue > kGuideMaxBytes) {
        if (error) *error = [NSError errorWithDomain:@"DmGuide" code:1 userInfo:@{NSLocalizedDescriptionKey:@"\u6587\u672c\u6587\u4ef6\u8bf7\u4e0d\u8d85\u8fc7 16 MB\u3002"}];
        return NO;
    }
    NSData *data = [NSData dataWithContentsOfURL:url options:NSDataReadingMappedIfSafe error:error];
    if (!data) return NO;
    NSString *text = nil;
    const unsigned char *bytes = data.bytes;
    BOOL utf16 = data.length >= 2 && ((bytes[0] == 0xff && bytes[1] == 0xfe) || (bytes[0] == 0xfe && bytes[1] == 0xff));
    if (utf16) text = [[NSString alloc] initWithData:data encoding:NSUnicodeStringEncoding];
    else text = [[NSString alloc] initWithData:data encoding:NSUTF8StringEncoding];
    if (!text && !utf16) text = [[NSString alloc] initWithData:data encoding:CFStringConvertEncodingToNSStringEncoding(kCFStringEncodingGB_18030_2000)];
    if (!text || [text rangeOfCharacterFromSet:[NSCharacterSet characterSetWithRange:NSMakeRange(0, 1)]].location != NSNotFound) {
        if (error) *error = [NSError errorWithDomain:@"DmGuide" code:2 userInfo:@{NSLocalizedDescriptionKey:@"\u65e0\u6cd5\u8bfb\u53d6\u6587\u672c\u7f16\u7801\uff0c\u8bf7\u4f7f\u7528 UTF-8\u3001UTF-16 \u6216 GB18030\u3002"}];
        return NO;
    }
    NSURL *stored = self.storedURL;
    if (![NSFileManager.defaultManager createDirectoryAtURL:[stored URLByDeletingLastPathComponent] withIntermediateDirectories:YES attributes:nil error:error] ||
        ![text writeToURL:stored atomically:YES encoding:NSUTF8StringEncoding error:error]) return NO;
    _textView.text = text; _position = 0; _textView.contentOffset = CGPointZero;
    [NSUserDefaults.standardUserDefaults setInteger:0 forKey:kGuidePosition];
    [NSUserDefaults.standardUserDefaults setObject:url.lastPathComponent forKey:kGuideName];
    [self setReading:NO];
    return YES;
}
- (void)documentPicker:(UIDocumentPickerViewController *)controller didPickDocumentsAtURLs:(NSArray<NSURL *> *)urls {
    if (!urls.count) return;
    BOOL access = [urls.firstObject startAccessingSecurityScopedResource];
    NSError *error;
    BOOL ok = [self importURL:urls.firstObject error:&error];
    if (access) [urls.firstObject stopAccessingSecurityScopedResource];
    if (!ok) {
        UIAlertController *alert = [UIAlertController alertControllerWithTitle:@"\u5bfc\u5165\u5931\u8d25" message:error.localizedDescription preferredStyle:UIAlertControllerStyleAlert];
        [alert addAction:[UIAlertAction actionWithTitle:@"\u597d" style:UIAlertActionStyleDefault handler:nil]];
        // The picker can still be dismissing when its delegate runs.
        [controller dismissViewControllerAnimated:YES completion:^{ [[self presenter] presentViewController:alert animated:YES completion:nil]; }];
    }
}
@end
