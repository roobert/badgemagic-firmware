#import <Cocoa/Cocoa.h>

@interface BadgeBrowser : NSView
// The last packet sequence accepted by the simulator, never raw editor contents.
@property(nonatomic,copy) NSData *preview;
@property(nonatomic,copy) NSString *summary;
@property(nonatomic,readonly) BOOL sending;
- (void)scan;
- (void)stop;
@end
