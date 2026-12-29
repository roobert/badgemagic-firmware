#import "Bluetooth.h"
#import "USB.h"
#import "Artwork.h"
#import <UniformTypeIdentifiers/UniformTypeIdentifiers.h>

static NSColor *rgb(int c) {
    return [NSColor colorWithSRGBRed:(c>>16)/255.0 green:((c>>8)&255)/255.0
                              blue:(c&255)/255.0 alpha:1];
}
static void box(NSRect rect, CGFloat radius, int color) {
    [rgb(color) setFill];
    [[NSBezierPath bezierPathWithRoundedRect:rect xRadius:radius yRadius:radius] fill];
}
@interface Panel : NSView
@property(copy) NSString *bits;
@end
@implementation Panel
- (BOOL)isFlipped { return YES; }
- (void)drawRect:(NSRect)dirty {
    box(self.bounds,0,0x191b1f);
    box(NSMakeRect(26,72,748,220),18,0x393c42);
    box(NSMakeRect(27,73,746,218),17,0x0b0c0f);
    NSBezierPath *on = [NSBezierPath bezierPath], *off = [NSBezierPath bezierPath];
    for (int x=0;x<44;x++) {
        int col = self.bits ? (int)strtol([[self.bits substringWithRange:NSMakeRange(3*x,3)] UTF8String],NULL,16) : 0;
        for (int y=0;y<11;y++) {
            NSBezierPath *dots = col & (1<<y) ? on : off;
            [dots appendBezierPathWithOvalInRect:NSMakeRect(50+x*16,96+y*16,12,12)];
        }
    }
    [rgb(0x28272a) setFill]; [off fill];
    [NSGraphicsContext saveGraphicsState];
    NSShadow *glow = [NSShadow new];
    glow.shadowBlurRadius = 9;
    glow.shadowOffset = NSZeroSize;
    glow.shadowColor = rgb(0xff431d);
    [glow set];
    [rgb(0xff6435) setFill]; [on fill];
    [NSGraphicsContext restoreGraphicsState];
    box(NSMakeRect(26,386,748,1),0,0x383a40);
}
@end

@interface Key : NSView
@property(copy) NSString *title;
@property(nonatomic) BOOL down;
@property BOOL tapped;
@end
@implementation Key
- (BOOL)isFlipped { return YES; }
- (BOOL)acceptsFirstMouse:(NSEvent *)event { return YES; }
- (void)setDown:(BOOL)v { if (v && !_down) _tapped=YES; _down=v; self.needsDisplay=YES; }
- (void)mouseDown:(NSEvent *)e { self.down=YES; }
- (void)mouseUp:(NSEvent *)e { self.down=NO; }
- (void)drawRect:(NSRect)dirty {
    box(self.bounds,10,_down ? 0xff703f : 0x494c53);
    box(NSInsetRect(self.bounds,1,1),9,_down ? 0x723824 : 0x2d3036);
    NSDictionary *attrs = @{NSFontAttributeName:[NSFont systemFontOfSize:15 weight:NSFontWeightSemibold],
                             NSForegroundColorAttributeName:rgb(0xfafafa)};
    NSSize size = [_title sizeWithAttributes:attrs];
    [_title drawAtPoint:NSMakePoint((self.bounds.size.width-size.width)/2, (self.bounds.size.height-size.height)/2)
         withAttributes:attrs];
}
@end

@interface App : NSObject <NSApplicationDelegate,NSWindowDelegate> {
    NSWindow *window;
    BadgeBrowser *browser;
    USBUpdater *usb;
    NSSegmentedControl *transport;
    Panel *panel;
    NSTextField *status, *feedback, *message, *pin, *stats;
    NSPopUpButton *effect;
    NSButton *pause, *sendButton;
    Key *keys[2];
    NSTask *task;
    NSFileHandle *input, *output;
    NSTimer *timer;
    BOOL busy, paused;
    NSString *pending, *pendingTitle;
    double last, feedbackUntil;
    int mask, ticks[2];
}
@end

@implementation App
- (NSTextField *)label:(NSString *)s rect:(NSRect)r size:(int)size color:(int)c {
    NSTextField *l=[NSTextField labelWithString:s];
    l.frame=r; l.textColor=rgb(c);
    l.font=[NSFont systemFontOfSize:size weight:size>=18 ? NSFontWeightBold : NSFontWeightMedium];
    [panel addSubview:l]; return l;
}
- (NSButton *)button:(NSString *)s rect:(NSRect)r action:(SEL)a {
    NSButton *b=[NSButton buttonWithTitle:s target:self action:a];
    b.frame=r; b.bezelStyle=NSBezelStyleRegularSquare; b.bordered=YES;
    [panel addSubview:b]; return b;
}
- (void)applicationDidFinishLaunching:(NSNotification *)note {
    NSMenu *bar=[NSMenu new];
    for (NSString *name in @[@"Badge Simulator",@"Edit"]) {
        NSMenu *m=[[NSMenu alloc] initWithTitle:name];
        [bar addItemWithTitle:name action:nil keyEquivalent:@""].submenu=m;
        if ([name isEqual:@"Edit"]) {
            [m addItemWithTitle:@"Cut" action:@selector(cut:) keyEquivalent:@"x"];
            [m addItemWithTitle:@"Copy" action:@selector(copy:) keyEquivalent:@"c"];
            [m addItemWithTitle:@"Paste" action:@selector(paste:) keyEquivalent:@"v"];
            [m addItemWithTitle:@"Select All" action:@selector(selectAll:) keyEquivalent:@"a"];
        } else {
            [m addItemWithTitle:@"Close" action:@selector(performClose:) keyEquivalent:@"w"];
            [m addItemWithTitle:@"Quit Badge Simulator" action:@selector(terminate:) keyEquivalent:@"q"];
        }
    }
    NSApp.mainMenu=bar;
    window=[[NSWindow alloc] initWithContentRect:NSMakeRect(0,0,1210,550)
        styleMask:NSWindowStyleMaskTitled|NSWindowStyleMaskClosable|NSWindowStyleMaskMiniaturizable
        backing:NSBackingStoreBuffered defer:NO];
    window.appearance=[NSAppearance appearanceNamed:NSAppearanceNameDarkAqua];
    window.title=@"Badge Magic  ·  Simulator and devices";
    window.delegate=self;
    panel=[[Panel alloc] initWithFrame:NSMakeRect(0,0,800,550)];
    NSView *root=[[NSView alloc] initWithFrame:NSMakeRect(0,0,1210,550)];
    window.contentView=root;
    [root addSubview:panel];
    if (NSScreen.mainScreen.visibleFrame.size.width<1210)
        [window setContentSize:NSMakeSize(NSScreen.mainScreen.visibleFrame.size.width,550)];
    root.bounds=NSMakeRect(0,0,1210,550);
    [self label:@"Badge Magic" rect:NSMakeRect(26,22,164,34) size:24 color:0xffffff];
    [self label:@"B1144C   /   44 × 11" rect:NSMakeRect(194,32,144,21) size:13 color:0xa7adb8];
    status=[self label:@"Starting…" rect:NSMakeRect(355,30,172,23) size:14 color:0x78dfb7];
    status.alignment=NSTextAlignmentRight;
    pause=[self button:@"Pause" rect:NSMakeRect(540,22,72,32) action:@selector(toggle:)];
    [self button:@"Restart" rect:NSMakeRect(620,22,76,32) action:@selector(restart:)];
    NSButton *fresh=[self button:@"Clear" rect:NSMakeRect(704,22,70,32) action:@selector(clear:)];
    fresh.toolTip=@"Erase simulated settings and restore HELLO";
    for (int i=0;i<2;i++) {
        keys[i]=[[Key alloc] initWithFrame:NSMakeRect(26+i*148,310,138,54)];
        keys[i].title=i ? @"↓   KEY2" : @"↑   KEY1";
        [panel addSubview:keys[i]];
    }
    [self label:@"Hold KEY2 for the menu. Tap ↑ or ↓ to move." rect:NSMakeRect(347,314,430,23) size:14 color:0xe5e7eb];
    [self label:@"Hold either key to select. Hold KEY2 for 3 s for the bootloader." rect:NSMakeRect(347,339,430,23) size:13 color:0xafb3bd];
    [self label:@"Message" rect:NSMakeRect(26,404,220,20) size:13 color:0xc2c6cd];
    [self label:@"Animation" rect:NSMakeRect(448,404,158,20) size:13 color:0xc2c6cd];
    message=[[NSTextField alloc] initWithFrame:NSMakeRect(26,430,408,34)];
    message.font=[NSFont systemFontOfSize:18];
    message.stringValue=@"HELLO"; message.placeholderString=@"Type a message";
    message.target=self; message.action=@selector(upload:);
    [panel addSubview:message];
    effect=[[NSPopUpButton alloc] initWithFrame:NSMakeRect(444,430,172,34) pullsDown:NO];
    [effect addItemsWithTitles:@[@"Scroll left",@"Scroll right",@"Scroll up",@"Scroll down",@"Fixed",@"Animation",@"Snowflake",@"Picture",@"Laser"]];
    [effect selectItemAtIndex:4]; effect.controlSize=NSControlSizeLarge;
    [panel addSubview:effect];
    sendButton=[self button:@"Preview text" rect:NSMakeRect(626,430,148,34) action:@selector(upload:)];
    sendButton.bezelColor=rgb(0xab421c);
    pin=[[NSTextField alloc] initWithFrame:NSMakeRect(26,474,86,26)];
    pin.placeholderString=@"PIN"; pin.hidden=YES;
    [panel addSubview:pin];
    feedback=[self label:@"" rect:NSMakeRect(26,478,745,22) size:13 color:0xfab18e];
    stats=[self label:@"" rect:NSMakeRect(26,513,575,23) size:12 color:0xa4a8b2];
    [self button:@"Import image…" rect:NSMakeRect(626,499,148,34) action:@selector(importImage:)];
    transport=[NSSegmentedControl segmentedControlWithLabels:@[@"Bluetooth",@"USB firmware"]
        trackingMode:NSSegmentSwitchTrackingSelectOne target:self action:@selector(changeTransport:)];
    transport.frame=NSMakeRect(815,500,380,34);
    transport.selectedSegment=0;
    [root addSubview:transport];
    browser=[[BadgeBrowser alloc] initWithFrame:NSMakeRect(800,0,410,490)];
    usb=[[USBUpdater alloc] initWithFrame:browser.frame]; usb.hidden=YES;
    [root addSubview:browser]; [root addSubview:usb];
    browser.summary=nil;
    [window center]; [window makeKeyAndOrderFront:nil];
    [window makeFirstResponder:nil]; [NSApp activateIgnoringOtherApps:YES];
    [NSEvent addLocalMonitorForEventsMatchingMask:NSEventMaskKeyDown|NSEventMaskKeyUp handler:^NSEvent *(NSEvent *e) {
        if (e.keyCode!=125 && e.keyCode!=126) return e;
        int i=e.keyCode==125;
        self->keys[i].down=e.type==NSEventTypeKeyDown;
        return nil;
    }];
    [self launch];
    if ([NSProcessInfo.processInfo.arguments containsObject:@"--scan"]) [browser scan];
}
- (void)changeTransport:(id)sender {
    if (browser.sending) { transport.selectedSegment=0; [self notice:@"Wait for the Bluetooth upload to finish."]; return; }
    if (usb.working) { transport.selectedSegment=1; return; }
    browser.hidden=transport.selectedSegment==1;
    usb.hidden=!browser.hidden;
    if (browser.hidden) [browser stop];
    else [browser scan];
}
- (BOOL)windowShouldClose:(NSWindow *)sender { return !usb.writing && !browser.sending; }
- (NSApplicationTerminateReply)applicationShouldTerminate:(NSApplication *)app {
    return (usb.writing || browser.sending) ? NSTerminateCancel : NSTerminateNow;
}
- (void)launch {
    task=[NSTask new];
    task.executableURL=[[NSBundle mainBundle] URLForResource:@"sim" withExtension:nil];
    task.arguments=@[@"preview"];
    NSPipe *in=[NSPipe pipe], *out=[NSPipe pipe];
    task.standardInput=in; task.standardOutput=out;
    input=in.fileHandleForWriting; output=out.fileHandleForReading;
    NSError *err=nil;
    if (![task launchAndReturnError:&err]) { feedback.stringValue=err.localizedDescription; return; }
    last=NSProcessInfo.processInfo.systemUptime;
    timer=[NSTimer timerWithTimeInterval:0.02 target:self selector:@selector(tick:) userInfo:nil repeats:YES];
    [NSRunLoop.mainRunLoop addTimer:timer forMode:NSRunLoopCommonModes];
}
- (void)windowDidResignKey:(NSNotification *)n { keys[0].down=keys[1].down=NO; }
- (BOOL)applicationShouldTerminateAfterLastWindowClosed:(NSApplication *)app { return YES; }
- (void)applicationWillTerminate:(NSNotification *)n { [browser stop]; [timer invalidate]; [input closeFile]; }
- (void)toggle:(id)sender { paused=!paused; pause.title=paused?@"Resume":@"Pause"; }
- (void)restart:(id)sender {
    if (!task.running) { [timer invalidate]; busy=NO; [self launch]; return; }
    if (paused) [self toggle:nil];
    pending=@"reset";
}
- (void)clear:(id)sender {
    browser.preview=nil; browser.summary=nil;
    [self restart:nil]; pending=@"clear"; pin.stringValue=@""; message.stringValue=@"HELLO"; [effect selectItemAtIndex:4];
}
- (void)notice:(NSString *)s {
    feedback.stringValue=s;
    feedbackUntil=NSProcessInfo.processInfo.systemUptime+4;
}
- (void)upload:(id)sender {
    NSString *s=message.stringValue;
    if (!s.length || s.length>213 || [s rangeOfString:@"[^ -~]" options:NSRegularExpressionSearch].location!=NSNotFound) {
        [self notice:@"Use 1–213 printable ASCII characters."]; return;
    }
    [self queue:s mode:effect.indexOfSelectedItem title:[NSString stringWithFormat:@"%@ · %@",effect.titleOfSelectedItem,s]];
}
- (void)importImage:(id)sender {
    NSOpenPanel *picker=[NSOpenPanel openPanel];
    picker.allowedContentTypes=@[UTTypePNG,UTTypeJPEG,UTTypeGIF,UTTypeTIFF,UTTypeBMP];
    NSButton *invert=[NSButton checkboxWithTitle:@"Light up dark pixels" target:nil action:nil];
    picker.accessoryView=invert; picker.accessoryViewDisclosed=YES;
    [picker beginSheetModalForWindow:window completionHandler:^(NSModalResponse result) {
        if (result!=NSModalResponseOK) return;
        NSString *title=nil;
        NSString *columns=BadgeArtwork(picker.URL,invert.state==NSControlStateValueOn,&title);
        if (!columns) { [self notice:@"Could not decode this image."]; return; }
        [self queue:columns mode:9 title:title];
    }];
}
- (void)queue:(NSString *)payload mode:(NSInteger)animation title:(NSString *)title {
    int code=-1;
    if (!pin.hidden && pin.stringValue.length) {
        if ([pin.stringValue rangeOfString:@"^[0-9]{4}$" options:NSRegularExpressionSearch].location==NSNotFound) {
            [self notice:@"Enter the four digits shown in BT-PAIRING."]; return;
        }
        code=pin.intValue;
    }
    if (paused) [self toggle:nil];
    pending=[NSString stringWithFormat:@"%ld %d %@",(long)animation,code,payload];
    pendingTitle=title;
    browser.preview=nil; browser.summary=nil;
    [window makeFirstResponder:nil];
}
- (void)tick:(NSTimer *)timer {
    double t=NSProcessInfo.processInfo.systemUptime;
    if (busy) return;
    int ms=MIN(100,MAX(1,round((t-last)*1000)));
    last=t;
    if (paused) { status.stringValue=@"Paused"; return; }
    mask=0;
    for (int i=0;i<2;i++) {
        if (keys[i].tapped) { ticks[i]=120; keys[i].tapped=NO; }
        if (keys[i].down || ticks[i]>0) mask |= 1<<i;
        ticks[i]=MAX(0,ticks[i]-ms);
    }
    BOOL control=[pending isEqual:@"clear"] || [pending isEqual:@"reset"];
    BOOL sent=pending && !control;
    NSString *title=sent ? pendingTitle : nil;
    NSString *line=control ? pending : [NSString stringWithFormat:@"%d %d %@",ms,mask,pending ?: @"-1 -1"];
    pending=nil; busy=YES;
    dispatch_async(dispatch_get_global_queue(QOS_CLASS_USER_INTERACTIVE,0), ^{
        NSString *response=nil;
        @try {
            [self->input writeData:[[line stringByAppendingString:@"\n"] dataUsingEncoding:NSUTF8StringEncoding]];
            NSMutableData *data=[NSMutableData data];
            while (data.length<4096) {
                NSData *chunk=self->output.availableData;
                if (!chunk.length) break;
                [data appendData:chunk];
                if (((const char *)data.bytes)[data.length-1]=='\n') break;
            }
            response=[[NSString alloc] initWithData:data encoding:NSUTF8StringEncoding];
        } @catch (NSException *exception) { NSLog(@"%@",exception); }
        dispatch_async(dispatch_get_main_queue(), ^{
            [self displayFrame:response title:title];
            self->busy=NO;
        });
    });
}
- (void)displayFrame:(NSString *)response title:(NSString *)title {
    NSArray<NSString *> *parts=[[response stringByTrimmingCharactersInSet:NSCharacterSet.newlineCharacterSet] componentsSeparatedByString:@" "];
    if ((parts.count!=6 && parts.count!=7) || parts[5].length!=132) {
        [timer invalidate]; status.stringValue=@"Stopped";
        feedback.stringValue=@"Simulator stopped. Click Restart to run again."; return;
    }
    if (![panel.bits isEqual:parts[5]]) {
        panel.bits=parts[5]; panel.needsDisplay=YES;
    }
    int mode=parts[0].intValue;
    NSArray *modes=@[@"Menu",@"Display",@"Pairing",@"Clock",@"Game",@"Shutting down",@"Off",@"Bootloader",@"Restarting"];
    status.stringValue=paused ? @"Paused" : modes[mode];
    pin.hidden=!parts[2].intValue;
    feedback.frame=NSMakeRect(pin.hidden?26:122,478,pin.hidden?746:646,23);
    stats.stringValue=[NSString stringWithFormat:@"Simulator    •    Peak heap  %@ / 2500 B    •    Errors  %@",parts[3],parts[4]];
    if (title && !pending) {
        switch (parts[1].intValue) {
            case 0:
                browser.preview=parts.count==7 ? BadgePackets(parts[6]) : nil;
                browser.summary=browser.preview ? [@"Preview · " stringByAppendingString:title] : nil;
                [self notice:browser.preview ? browser.summary : @"No packets available. Preview again."];
                break;
            case -4: case -5: [self notice:@"Open BT-PAIRING and enter the displayed PIN."]; break;
            default: [self notice:@"Message rejected. Check the badge state."]; break;
        }
    }
    if (mode==6) feedback.stringValue=@"Hold KEY1 for one second to wake the badge.";
    else if (mode==7) feedback.stringValue=@"Simulated bootloader. Click Restart to return to the display.";
    else if (NSProcessInfo.processInfo.systemUptime>feedbackUntil)
        feedback.stringValue=pin.hidden ? @"Fixed fits 7 characters per page. Choose Scroll left for longer text." : @"Use the code shown in BT-PAIRING.";
    if (mode>=6) feedbackUntil=0;
}
@end

int main(void) {
    @autoreleasepool {
        NSApplication *app=[NSApplication sharedApplication];
        [app setActivationPolicy:NSApplicationActivationPolicyRegular];
        App *delegate=[App new]; app.delegate=delegate;
        [app run];
    }
    return 0;
}
