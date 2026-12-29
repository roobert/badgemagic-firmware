#import "Bluetooth.h"
#import <CoreBluetooth/CoreBluetooth.h>

static CBUUID *uuid(NSString *value) { return [CBUUID UUIDWithString:value]; }

static NSTextField *label(NSView *view, NSRect r, CGFloat size, BOOL bold) {
    NSTextField *l=[NSTextField labelWithString:@""];
    l.frame=r;
    l.font=[NSFont systemFontOfSize:size weight:bold ? NSFontWeightSemibold : NSFontWeightRegular];
    l.textColor=bold ? NSColor.labelColor : NSColor.secondaryLabelColor;
    l.lineBreakMode=NSLineBreakByTruncatingTail;
    [view addSubview:l];
    return l;
}
static NSButton *button(NSView *view, NSRect r, NSString *title, id target, SEL action) {
    NSButton *b=[NSButton buttonWithTitle:title target:target action:action];
    b.frame=r;
    [view addSubview:b];
    return b;
}

@interface FlippedList : NSView
@end
@implementation FlippedList
- (BOOL)isFlipped { return YES; }
@end

// One connection, write queue and timeout per badge. All callbacks run on the main queue.
@interface BadgeRow : NSView <CBPeripheralDelegate>
@property(nonatomic,weak) BadgeBrowser *browser;
@property(nonatomic,strong) CBPeripheral *device;
@property(nonatomic,strong) CBCharacteristic *writer, *battery;
@property(nonatomic,strong) NSString *model, *version, *charge, *advertisedName;
@property(nonatomic,strong) NSData *job;
@property(nonatomic) NSUInteger position;
@property(nonatomic,strong) NSTextField *identity, *details, *status;
@property(nonatomic,strong) NSSecureTextField *pin;
@property(nonatomic,strong) NSButton *connect, *sendButton;
@property(nonatomic,strong) NSTimer *timeout;
- (void)connected;
- (void)disconnected:(NSString *)reason;
- (void)refresh;
@end

@interface BadgeBrowser () <CBCentralManagerDelegate>
@property(nonatomic,strong) CBCentralManager *central;
@property(nonatomic,strong) NSMutableDictionary<NSUUID *, BadgeRow *> *rows;
@property(nonatomic,strong) FlippedList *list;
@property(nonatomic,strong) NSTextField *status, *previewLabel;
@property(nonatomic,strong) NSButton *scanButton;
@property(nonatomic,strong) NSTimer *scanTimer;
@property(nonatomic) BOOL requested;
@end

@implementation BadgeRow
- (instancetype)initWithFrame:(NSRect)frame {
    if (!(self=[super initWithFrame:frame])) return nil;
    self.wantsLayer=YES;
    self.layer.backgroundColor=[NSColor colorWithWhite:0.16 alpha:1].CGColor;
    self.layer.cornerRadius=12;
    _identity=label(self,NSMakeRect(14,112,335,22),14,YES);
    _details=label(self,NSMakeRect(14,86,335,20),13,NO);
    _status=label(self,NSMakeRect(14,61,335,21),12,NO);
    _connect=button(self,NSMakeRect(8,15,115,34),@"Connect",self,@selector(toggle:));
    _pin=[[NSSecureTextField alloc] initWithFrame:NSMakeRect(130,20,83,24)];
    _pin.placeholderString=@"PIN";
    _pin.toolTip=@"Only when badge security is enabled. Use the four digits shown under BT-PAIRING.";
    [self addSubview:_pin];
    _sendButton=button(self,NSMakeRect(220,15,136,34),@"Send preview",self,@selector(sendPreview:));
    _sendButton.enabled=NO;
    return self;
}
- (void)refresh {
    _details.stringValue=[NSString stringWithFormat:@"Firmware  %@     •     Battery  %@",_version ?: @"—",_charge ?: @"—"];
    _sendButton.enabled=(_device.state==CBPeripheralStateConnected && _writer &&
        ([_model isEqual:@"BM1144"] || [_model isEqual:@"BM1144-C"]) && !_job && _browser.preview.length>0);
    _pin.enabled=!_job;
    _connect.enabled=!_job && _device.state!=CBPeripheralStateDisconnecting;
}
- (void)deadline:(NSTimeInterval)seconds {
    [_timeout invalidate];
    __weak BadgeRow *weak=self;
    _timeout=[NSTimer scheduledTimerWithTimeInterval:seconds repeats:NO block:^(NSTimer *timer) {
        BadgeRow *row=weak;
        if (!row) return;
        row.status.stringValue=@"Timed out. Disconnecting…";
        [row.browser.central cancelPeripheralConnection:row.device];
    }];
}
- (void)toggle:(id)sender {
    if (_device.state!=CBPeripheralStateDisconnected) {
        _connect.enabled=NO;
        _sendButton.enabled=NO;
        _status.stringValue=@"Disconnecting…";
        [_browser.central cancelPeripheralConnection:_device];
        return;
    }
    _status.stringValue=@"Connecting…";
    _connect.title=@"Cancel";
    [_browser.central connectPeripheral:_device options:nil];
    [self deadline:25];
}
- (void)connected {
    _device.delegate=self;
    _connect.title=@"Disconnect";
    _connect.enabled=YES;
    _status.stringValue=@"Reading badge information…";
    [self deadline:25];
    [_device discoverServices:@[uuid(@"FEE0"),uuid(@"180A"),uuid(@"180F")]];
}
- (void)disconnected:(NSString *)reason {
    [_timeout invalidate];
    _device.delegate=nil;
    _writer=nil; _battery=nil; _model=nil; _version=nil; _charge=nil;
    BOOL timedOut=[_status.stringValue hasPrefix:@"Timed out"];
    _status.stringValue=_job ? @"Disconnected during upload. Check the badge." :
        timedOut ? @"Timed out. Wake the badge and retry." : reason;
    _job=nil; _pin.stringValue=@"";
    _connect.title=@"Connect"; _connect.enabled=YES;
    [self refresh];
}
- (void)peripheral:(CBPeripheral *)p didDiscoverServices:(NSError *)error {
    if (error || !p.services.count) {
        [_timeout invalidate];
        _status.stringValue=error.localizedDescription ?: @"No compatible service found."; return;
    }
    BOOL hasInfo=NO,hasUpload=NO;
    for (CBService *s in p.services) {
        hasInfo |= [s.UUID isEqual:uuid(@"180A")];
        hasUpload |= [s.UUID isEqual:uuid(@"FEE0")];
        if ([s.UUID isEqual:uuid(@"FEE0")]) [p discoverCharacteristics:@[uuid(@"FEE1")] forService:s];
        if ([s.UUID isEqual:uuid(@"180A")]) [p discoverCharacteristics:@[uuid(@"2A24"),uuid(@"2A26")] forService:s];
        if ([s.UUID isEqual:uuid(@"180F")]) [p discoverCharacteristics:@[uuid(@"2A19")] forService:s];
    }
    if (!hasInfo || !hasUpload) {
        [_timeout invalidate];
        _status.stringValue=@"Missing model or upload service. Read only.";
    }
}
- (void)checkReady {
    if (_model && !([_model isEqual:@"BM1144"] || [_model isEqual:@"BM1144-C"])) {
        [_timeout invalidate]; _status.stringValue=@"Unsupported model. Upload disabled.";
    } else if (_writer && _model && !_job) {
        [_timeout invalidate]; _status.stringValue=[NSString stringWithFormat:@"%@ connected",_model];
    }
    [self refresh];
}
- (void)peripheral:(CBPeripheral *)p didDiscoverCharacteristicsForService:(CBService *)s error:(NSError *)error {
    if (error) { _status.stringValue=error.localizedDescription; return; }
    for (CBCharacteristic *c in s.characteristics) {
        if ([c.UUID isEqual:uuid(@"FEE1")] && [s.UUID isEqual:uuid(@"FEE0")] &&
            (c.properties & CBCharacteristicPropertyWrite) && [p maximumWriteValueLengthForType:CBCharacteristicWriteWithResponse]>=16)
            _writer=c;
        if (![c.UUID isEqual:uuid(@"FEE1")] && (c.properties & CBCharacteristicPropertyRead)) {
            if ([c.UUID isEqual:uuid(@"2A19")]) _battery=c;
            [p readValueForCharacteristic:c];
        }
    }
    [self checkReady];
}
- (void)peripheral:(CBPeripheral *)p didUpdateValueForCharacteristic:(CBCharacteristic *)c error:(NSError *)error {
    if (error || !c.value.length) {
        if ([c.UUID isEqual:uuid(@"2A24")]) _status.stringValue=@"Could not verify badge model.";
        return;
    }
    if ([c.UUID isEqual:uuid(@"2A19")]) {
        unsigned level=*(const uint8_t *)c.value.bytes;
        _charge=level<=100 ? [NSString stringWithFormat:@"%u%%",level] : @"—";
    } else {
        NSString *s=[[NSString alloc] initWithData:c.value encoding:NSUTF8StringEncoding];
        if ([c.UUID isEqual:uuid(@"2A26")]) _version=s;
        if ([c.UUID isEqual:uuid(@"2A24")]) { _model=s; [self checkReady]; }
    }
    [self refresh];
}
- (void)peripheral:(CBPeripheral *)p didModifyServices:(NSArray<CBService *> *)invalidated {
    [_browser.central cancelPeripheralConnection:p];
}
- (void)sendPreview:(id)sender {
    if (!_sendButton.enabled || _job) return;
    NSMutableData *packets=[NSMutableData data];
    NSString *code=_pin.stringValue;
    if (code.length) {
        if (code.length!=4 || [code rangeOfString:@"^[0-9]{4}$" options:NSRegularExpressionSearch].location==NSNotFound) {
            _status.stringValue=@"Enter four PIN digits or leave blank."; return;
        }
        [packets appendData:[code dataUsingEncoding:NSASCIIStringEncoding]];
        packets.length=16;
    }
    NSData *preview=_browser.preview;
    if (!preview.length || preview.length%16) return;
    // The badge uses the upload time to synchronize its clock, even after
    // a preview has been left on screen for a while.
    NSUInteger base=packets.length;
    [packets appendData:preview];
    NSDateComponents *now=[NSCalendar.currentCalendar components:NSCalendarUnitHour|NSCalendarUnitMinute|NSCalendarUnitSecond fromDate:NSDate.date];
    uint8_t stamp[]={(uint8_t)now.hour,(uint8_t)now.minute,(uint8_t)now.second};
    [packets replaceBytesInRange:NSMakeRange(base+41,3) withBytes:stamp];
    _job=[packets copy]; _position=0;
    _pin.stringValue=@"";
    [self refresh];
    [self writeNext];
}
- (void)writeNext {
    if (_position==_job.length) {
        [_timeout invalidate]; _job=nil;
        _status.stringValue=@"All packets acknowledged by badge.";
        if (_battery) [_device readValueForCharacteristic:_battery];
        [self refresh]; return;
    }
    _status.stringValue=[NSString stringWithFormat:@"Sending packet %lu of %lu…",
                         (unsigned long)(_position/16+1),(unsigned long)(_job.length/16)];
    [self deadline:10];
    [_device writeValue:[_job subdataWithRange:NSMakeRange(_position,16)]
        forCharacteristic:_writer type:CBCharacteristicWriteWithResponse];
}
- (void)peripheral:(CBPeripheral *)p didWriteValueForCharacteristic:(CBCharacteristic *)c error:(NSError *)error {
    if (!_job || c!=_writer) return;
    if (error) {
        [_timeout invalidate]; _job=nil;
        _status.stringValue=@"Upload rejected. Check BT-PAIRING and PIN.";
        _status.toolTip=error.localizedDescription;
        [self refresh]; return;
    }
    _position+=16;
    [self writeNext];
}
@end

@implementation BadgeBrowser
- (instancetype)initWithFrame:(NSRect)frame {
    if (!(self=[super initWithFrame:frame])) return nil;
    NSView *v=self;
    label(v,NSMakeRect(18,450,244,30),21,YES).stringValue=@"Nearby badges";
    _scanButton=button(v,NSMakeRect(280,449,118,32),@"Scan",self,@selector(toggleScan:));
    _status=label(v,NSMakeRect(18,411,380,35),13,NO);
    _status.maximumNumberOfLines=2; _status.lineBreakMode=NSLineBreakByWordWrapping;
    NSScrollView *scroll=[[NSScrollView alloc] initWithFrame:NSMakeRect(17,95,378,310)];
    scroll.hasVerticalScroller=YES; scroll.drawsBackground=NO;
    _list=[[FlippedList alloc] initWithFrame:NSMakeRect(0,0,360,310)];
    scroll.documentView=_list; [v addSubview:scroll];
    _previewLabel=label(v,NSMakeRect(18,65,375,23),14,YES);
    NSTextField *hint=label(v,NSMakeRect(18,10,376,50),13,NO);
    hint.lineBreakMode=NSLineBreakByWordWrapping; hint.maximumNumberOfLines=3;
    hint.stringValue=@"Send preview replaces the badge’s saved messages. Leave PIN empty unless SECURITY is enabled.";
    _rows=[NSMutableDictionary dictionary];
    _status.stringValue=@"Scan for nearby Bluetooth badges.";
    return self;
}
- (void)setSummary:(NSString *)summary {
    _summary=[summary copy];
    _previewLabel.stringValue=summary ?: @"Preview a message or image first.";
    _previewLabel.toolTip=_previewLabel.stringValue;
    for (BadgeRow *row in _rows.allValues) [row refresh];
}
- (void)toggleScan:(id)sender {
    if (_central.isScanning) [self finishScan]; else [self scan];
}
- (void)scan {
    _requested=YES;
    if (!_central) {
        _status.stringValue=@"Waiting for Bluetooth permission…";
        _central=[[CBCentralManager alloc] initWithDelegate:self queue:nil];
    } else [self centralManagerDidUpdateState:_central];
}
- (void)centralManagerDidUpdateState:(CBCentralManager *)central {
    if (central.state==CBManagerStatePoweredOn) {
        if (!_requested || central.isScanning) return;
        for (BadgeRow *row in _list.subviews.copy) {
            if (row.device.state==CBPeripheralStateDisconnected) {
                [_rows removeObjectForKey:row.device.identifier];
                [row removeFromSuperview];
            }
        }
        [self arrange];
        [central scanForPeripheralsWithServices:@[uuid(@"FEE0")] options:nil];
        _status.stringValue=@"Scanning for badges…";
        _scanButton.title=@"Stop scan";
        __weak BadgeBrowser *weak=self;
        _scanTimer=[NSTimer scheduledTimerWithTimeInterval:15 repeats:NO block:^(NSTimer *t){ [weak finishScan]; }];
        return;
    }
    [_scanTimer invalidate]; _scanButton.title=@"Scan";
    for (BadgeRow *row in _rows.allValues) [row disconnected:@"Bluetooth unavailable."];
    [_rows removeAllObjects]; _list.subviews=@[];
    switch (central.state) {
        case CBManagerStateUnauthorized: _status.stringValue=@"Allow Badge Simulator in System Settings → Privacy & Security → Bluetooth."; break;
        case CBManagerStatePoweredOff: _status.stringValue=@"Turn on Bluetooth to scan."; break;
        case CBManagerStateUnsupported: _status.stringValue=@"Bluetooth LE is unavailable on this Mac."; break;
        default: _status.stringValue=@"Waiting for the Bluetooth adapter…"; break;
    }
}
- (void)arrange {
    NSUInteger i=0;
    for (BadgeRow *r in _list.subviews) [r setFrameOrigin:NSMakePoint(0,154*i++)];
    [_list setFrameSize:NSMakeSize(360,MAX(310,i*154))];
}
- (void)finishScan {
    _requested=NO;
    if (_central.isScanning) [_central stopScan];
    [_scanTimer invalidate]; _scanButton.title=@"Scan again";
    _status.stringValue=_rows.count ? @"Choose a badge by its local ID and signal strength." :
        @"No badges found. Wake the badge and disconnect any other Bluetooth client.";

}
- (void)centralManager:(CBCentralManager *)central didDiscoverPeripheral:(CBPeripheral *)p
    advertisementData:(NSDictionary *)ad RSSI:(NSNumber *)rssi {
    if (!_requested) return;

    BadgeRow *row=_rows[p.identifier];
    if (!row) {
        row=[[BadgeRow alloc] initWithFrame:NSMakeRect(0,0,360,144)];
        row.device=p; row.browser=self;
        _rows[p.identifier]=row; [_list addSubview:row]; [self arrange];
        row.status.stringValue=@"Available";
        [row refresh];
    }
    // Firmware pads the scan response local name with NULs to 20 bytes.
    NSString *name=ad[CBAdvertisementDataLocalNameKey] ?: row.advertisedName ?: p.name ?: @"Badge";
    name=[name stringByTrimmingCharactersInSet:NSCharacterSet.controlCharacterSet];
    row.advertisedName=name;
    NSString *shortID=[p.identifier.UUIDString substringToIndex:6];
    row.identity.stringValue=[NSString stringWithFormat:@"%@   ·   %@   ·   %@ dBm",shortID,name,rssi];
    row.identity.toolTip=p.identifier.UUIDString;
    _status.stringValue=[NSString stringWithFormat:@"Scanning…  %lu found",(unsigned long)_rows.count];
}
- (void)centralManager:(CBCentralManager *)central didConnectPeripheral:(CBPeripheral *)p {
    if (self.hidden) { [central cancelPeripheralConnection:p]; return; }
    [_rows[p.identifier] connected];
}
- (void)centralManager:(CBCentralManager *)central didFailToConnectPeripheral:(CBPeripheral *)p error:(NSError *)error {
    [_rows[p.identifier] disconnected:error.localizedDescription ?: @"Could not connect."];
}
- (void)centralManager:(CBCentralManager *)central didDisconnectPeripheral:(CBPeripheral *)p error:(NSError *)error {
    [_rows[p.identifier] disconnected:error.localizedDescription ?: @"Disconnected"];
}
- (BOOL)sending {
    for (BadgeRow *row in _rows.allValues) if (row.job) return YES;
    return NO;
}
- (void)stop {
    if (!_central) return;
    [self finishScan];
    for (BadgeRow *row in _rows.allValues)
        if (row.device.state!=CBPeripheralStateDisconnected) [_central cancelPeripheralConnection:row.device];
}

@end
