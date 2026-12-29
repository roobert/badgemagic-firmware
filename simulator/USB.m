#import "USB.h"
#import <CommonCrypto/CommonDigest.h>
#import <UniformTypeIdentifiers/UniformTypeIdentifiers.h>

static NSString *digest(NSData *data) {
    unsigned char hash[CC_SHA256_DIGEST_LENGTH];
    CC_SHA256(data.bytes,(CC_LONG)data.length,hash);
    NSMutableString *s=[NSMutableString string];
    for (NSUInteger i=0;i<sizeof hash;i++) [s appendFormat:@"%02x",hash[i]];
    return s;
}

static NSString *knownImage(NSData *data, NSURL *url) {
    if (!data.length || data.length>448*1024) return nil;
    NSString *sum=digest(data);
    if ([sum isEqual:@"a64672714af37e34473e476ea930760d58e49c484388fdde3a9cf3952291e400"])
        return @"Integrated · 9345582";
    if ([sum isEqual:@"efaf6dec2fea08b4ca1e79116620e28aa80288a6353073f5b4bb5d8707a695df"])
        return @"Original fork · fabi5";
    // Locally generated receipt. Detects wrong builds and corruption, not provenance.
    NSString *receipt=[NSString stringWithContentsOfURL:[url URLByAppendingPathExtension:@"b1144c"]
        encoding:NSUTF8StringEncoding error:nil];
    if ([receipt isEqual:[NSString stringWithFormat:@"B1144C single 2 PB6 %@\n",sum]])
        return @"Local B1144C build";
    return nil;
}

static NSString *chipID(NSString *info) {
    if (![info containsString:@"Chip: CH582[0x8216] (Code Flash: 448KiB, Data EEPROM: 32KiB)"] ||
        ![info containsString:@"BTVER(bootloader ver): 02.40"]) return nil;
    NSRegularExpression *re=[NSRegularExpression regularExpressionWithPattern:
        @"Chip UID: ([0-9A-F]{2}(?:-[0-9A-F]{2}){7})(?![0-9A-F-])" options:NSRegularExpressionCaseInsensitive error:nil];
    NSTextCheckingResult *m=[re firstMatchInString:info options:0 range:NSMakeRange(0,info.length)];
    return m ? [[info substringWithRange:[m rangeAtIndex:1]] uppercaseString] : nil;
}

@interface USBUpdater ()
@property(nonatomic,strong) NSTextField *file, *checksum, *target, *status;
@property(nonatomic,strong) NSButton *choose, *detect, *write;
@property(nonatomic,strong) NSData *image;
@property(nonatomic,copy) NSString *uid, *tool;
@property(nonatomic,readwrite) BOOL working, writing;
@end

@implementation USBUpdater
- (NSTextField *)line:(NSString *)text top:(int)y height:(int)h size:(int)size {
    NSTextField *l=[NSTextField wrappingLabelWithString:text];
    l.frame=NSMakeRect(18,490-y-h,374,h);
    l.font=[NSFont systemFontOfSize:size weight:size>14 ? NSFontWeightSemibold : NSFontWeightRegular];
    l.textColor=size>14 ? NSColor.labelColor : NSColor.secondaryLabelColor;
    [self addSubview:l]; return l;
}
- (NSButton *)button:(NSString *)title x:(int)x y:(int)y width:(int)w action:(SEL)action {
    NSButton *b=[NSButton buttonWithTitle:title target:self action:action];
    b.frame=NSMakeRect(x,490-y-34,w,34);
    [self addSubview:b]; return b;
}
- (instancetype)initWithFrame:(NSRect)frame {
    if (!(self=[super initWithFrame:frame])) return nil;
    [self line:@"B1144C   /   Single boot" top:8 height:30 size:19];
    [self line:@"Firmware image" top:54 height:24 size:15];
    _choose=[self button:@"Choose .bin…" x:243 y:45 width:154 action:@selector(chooseImage:)];
    _file=[self line:@"Choose a trusted two-key B1144C image." top:84 height:38 size:13];
    _checksum=[self line:@"" top:123 height:42 size:12];
    _checksum.selectable=YES;
    _checksum.lineBreakMode=NSLineBreakByCharWrapping;
    [self line:@"USB bootloader" top:182 height:24 size:15];
    _detect=[self button:@"Detect badge" x:243 y:173 width:154 action:@selector(detectChip:)];
    [self line:@"Connect only one badge via USB. Click Detect badge, then hold KEY2 until one pixel lights up." top:211 height:54 size:13];
    _target=[self line:@"No chip verified" top:267 height:54 size:14];
    _target.selectable=YES;
    _status=[self line:@"" top:324 height:80 size:13];
    _status.textColor=[NSColor systemOrangeColor];
    _write=[self button:@"Review firmware update…" x:12 y:421 width:386 action:@selector(review:)];
    NSArray *paths=@[@"~/.cargo/bin/wchisp",@"/opt/homebrew/bin/wchisp",@"/usr/local/bin/wchisp"];
    for (NSString *path in paths) {
        if ([NSFileManager.defaultManager isExecutableFileAtPath:path.stringByExpandingTildeInPath]) {
            _tool=path.stringByExpandingTildeInPath; break;
        }
    }
    if (!_tool) _status.stringValue=@"Install wchisp and reopen the app.";
    NSURL *root=NSBundle.mainBundle.bundleURL;
    for (int i=0;i<3;i++) root=root.URLByDeletingLastPathComponent;
    NSURL *build=[root URLByAppendingPathComponent:@"build/b1144c/badgemagic-ch582.bin"];
    if ([build checkResourceIsReachableAndReturnError:nil]) [self loadImage:build];
    [self refresh];
    return self;
}
- (void)refresh {
    _choose.enabled=!_working;
    _detect.enabled=_tool && !_working;
    _write.enabled=_tool && _image && _uid && !_working;
}
- (void)loadImage:(NSURL *)url {
    NSNumber *size=nil;
    [url getResourceValue:&size forKey:NSURLFileSizeKey error:nil];
    NSData *data=size && size.unsignedLongLongValue<=448*1024 ? [NSData dataWithContentsOfURL:url] : nil;
    NSString *name=knownImage(data,url);
    _image=name ? data : nil;
    _file.toolTip=url.path;
    _file.stringValue=name ? [NSString stringWithFormat:@"%@   •   %lu bytes\n%@",name,(unsigned long)data.length,url.lastPathComponent] :
        @"Unrecognized image. Use fabi5 or a verified local make b1144c build.";
    _checksum.stringValue=name ? [@"SHA-256  " stringByAppendingString:digest(data)] : @"";
    if (_tool) _status.stringValue=@"";
    [self refresh];
}
- (void)chooseImage:(id)sender {
    NSOpenPanel *picker=NSOpenPanel.openPanel;
    picker.allowedContentTypes=@[[UTType typeWithFilenameExtension:@"bin"] ?: UTTypeData];
    [picker beginSheetModalForWindow:self.window completionHandler:^(NSModalResponse result) {
        if (result==NSModalResponseOK) [self loadImage:picker.URL];
    }];
}
// Run only the installed programmer. No shell expansion, including for paths.
- (NSString *)run:(NSArray<NSString *> *)args {
    NSTask *task=[NSTask new];
    task.executableURL=[NSURL fileURLWithPath:_tool];
    task.arguments=[@[@"--usb"] arrayByAddingObjectsFromArray:args];
    NSPipe *pipe=[NSPipe pipe];
    task.standardOutput=pipe; task.standardError=pipe;
    if (![task launchAndReturnError:nil]) return nil;
    NSData *bytes=[pipe.fileHandleForReading readDataToEndOfFile];
    [task waitUntilExit];
    return task.terminationStatus==0 ? [[NSString alloc] initWithData:bytes encoding:NSUTF8StringEncoding] : nil;
}
- (NSString *)inspect:(BOOL)wait {
    NSString *probe=[self run:wait ? @[@"--retry",@"30",@"probe"] : @[@"probe"]];
    if (![probe containsString:@"Found 1 USB device"]) return nil;
    return chipID([self run:@[@"info"]]);
}
- (void)detectChip:(id)sender {
    if (_working) return;
    _working=YES; _uid=nil; [self refresh];
    _target.stringValue=@"Listening for 30 seconds…";
    _status.stringValue=@"Hold KEY2 now. This check is read-only.";
    dispatch_async(dispatch_get_global_queue(QOS_CLASS_USER_INITIATED,0), ^{
        NSString *uid=[self inspect:YES];
        dispatch_async(dispatch_get_main_queue(), ^{
            self.uid=uid; self.working=NO;
            self.target.stringValue=uid ? [NSString stringWithFormat:@"CH582  ·  448 KiB  ·  ISP 02.40\nUID  %@",uid] : @"No verified chip";
            self.status.stringValue=uid ? @"Check that the board is B1144C, USB-C, two keys and 44 × 11 LEDs. Chip ID alone cannot confirm wiring." :
                @"Expected one CH582 in ISP mode with bootloader 02.40. Check the USB data cable and retry.";
            [self refresh];
        });
    });
}
- (void)review:(id)sender {
    if (!_write.enabled) return;
    NSAlert *alert=[NSAlert new];
    alert.messageText=@"Replace this badge’s firmware?";
    alert.informativeText=[NSString stringWithFormat:
        @"%@\n\nCH582  ·  %@\n%@\n\nOnly proceed with one B1144C two-key badge connected. This resets chip configuration and overwrites code flash. Recovery is not guaranteed. If the pixel disappeared, hold KEY2 again after confirming. Keep USB connected until verification finishes.",
        _file.stringValue,_uid,_checksum.stringValue];
    [alert addButtonWithTitle:@"Cancel"];
    [alert addButtonWithTitle:@"Update firmware"];
    [alert beginSheetModalForWindow:self.window completionHandler:^(NSModalResponse response) {
        if (response==NSAlertSecondButtonReturn) [self install];
    }];
}
- (void)install {
    if (!_uid || !_image || _working) return;
    _working=YES; _writing=YES; [self refresh];
    _status.stringValue=@"Rechecking chip ID. If needed, hold KEY2 again within 30 seconds.";
    dispatch_async(dispatch_get_global_queue(QOS_CLASS_USER_INITIATED,0), ^{
        NSString *result=[self program];
        dispatch_async(dispatch_get_main_queue(), ^{
            self.status.stringValue=result;
            self.uid=nil; self.working=NO; self.writing=NO;
            self.target.stringValue=@"Detect again before another update.";
            [self refresh];
        });
    });
}
- (NSString *)program {
    NSURL *tmp=[[NSURL fileURLWithPath:NSTemporaryDirectory()] URLByAppendingPathComponent:
        [NSUUID.UUID.UUIDString stringByAppendingPathExtension:@"bin"]];
    if (![_image writeToURL:tmp options:NSDataWritingWithoutOverwriting error:nil])
        return @"Could not stage firmware. Nothing written.";
    @try {
        if (![[self inspect:YES] isEqual:_uid]) return @"Missing or different chip. Nothing written.";
        dispatch_async(dispatch_get_main_queue(), ^{
            self.status.stringValue=@"Updating and verifying firmware. Leave the badge connected.";
        });
        if (![self run:@[@"config",@"reset"]]) return @"Chip configuration failed. No firmware flashed.";
        if (![[self inspect:NO] isEqual:_uid]) return @"Chip changed or left ISP after configuration. Firmware write stopped.";
        NSString *log=[self run:@[@"flash",tmp.path]];
        if (![log containsString:@"Verify OK"]) return @"Update could not be verified. Re-enter ISP and retry with a known-good image.";
        return @"Firmware verified. Check that the badge restarts.";
    } @finally {
        [NSFileManager.defaultManager removeItemAtURL:tmp error:nil];
    }
}
@end
