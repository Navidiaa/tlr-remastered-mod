// An offline text reader behind the tabletop gamepad. Its toolbar stays above the pad.
#pragma once
#import <UIKit/UIKit.h>

@interface DmGuidePanel : NSObject <UIDocumentPickerDelegate, UITextViewDelegate>
@property (nonatomic, readonly) UITextView *textView;
@property (nonatomic, readonly) UIView *toolbar;
@property (nonatomic, readonly) BOOL active;
@property (nonatomic, readonly) BOOL reading;
@property (nonatomic, copy) void (^readingChanged)(BOOL reading);
- (void)arrangeInView:(UIView *)view frame:(CGRect)frame active:(BOOL)active;
- (void)setReading:(BOOL)reading;
- (BOOL)importURL:(NSURL *)url error:(NSError **)error;
- (void)savePosition;
@end
