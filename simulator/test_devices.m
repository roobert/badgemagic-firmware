// Compile the controllers into the test so all device I/O can be replaced.
#import "USB.m"
#import "Bluetooth.m"
#import "Artwork.h"
#include <assert.h>

@interface FakeUSB : USBUpdater
@property(nonatomic) int count, resets, flashes;
@property(nonatomic,copy) NSString *reply;
@property(nonatomic) BOOL verify;
@end
@implementation FakeUSB
- (NSString *)run:(NSArray *)args {
    if ([args.lastObject isEqual:@"probe"]) return [NSString stringWithFormat:@"Found %d USB device",self.count];
    if ([args.lastObject isEqual:@"info"]) return self.reply;
    if ([args.firstObject isEqual:@"config"]) { self.resets++; return @"OK"; }
    assert([args.firstObject isEqual:@"flash"]);
    assert([[NSData dataWithContentsOfFile:args.lastObject] isEqual:self.image]);
    self.flashes++;
    return self.verify ? @"Verify OK" : nil;
}
@end

@interface FakeRadio : NSObject
@property(nonatomic,strong) NSMutableData *received;
@end
@implementation FakeRadio
- (CBPeripheralState)state { return CBPeripheralStateConnected; }
- (void)writeValue:(NSData *)data forCharacteristic:(CBCharacteristic *)c type:(CBCharacteristicWriteType)type {
    assert(data.length==16 && type==CBCharacteristicWriteWithResponse);
    [_received appendData:data];
}
@end

static void testUSB(void) {
    NSString *uid=@"01-02-03-04-05-06-07-08";
    NSString *info=[@"Chip: CH582[0x8216] (Code Flash: 448KiB, Data EEPROM: 32KiB)\nBTVER(bootloader ver): 02.40\nChip UID: " stringByAppendingString:uid];
    assert([chipID(info) isEqual:uid]);
    assert(!chipID([info stringByReplacingOccurrencesOfString:@"CH582" withString:@"CH583"]));
    assert(!chipID([info stringByReplacingOccurrencesOfString:@"02.40" withString:@"00.00"]));
    FakeUSB *u=[[FakeUSB alloc] initWithFrame:NSMakeRect(0,0,410,490)];
    u.reply=info; u.uid=uid; u.image=[@"test payload" dataUsingEncoding:NSUTF8StringEncoding];
    NSURL *url=[NSURL fileURLWithPath:@"build/fixture.bin"];
    assert(!knownImage(u.image,url));
    NSURL *receipt=[url URLByAppendingPathExtension:@"b1144c"];
    NSString *bound=[NSString stringWithFormat:@"B1144C single 2 PB6 %@\n",digest(u.image)];
    assert([bound writeToURL:receipt atomically:YES encoding:NSUTF8StringEncoding error:nil]);
    assert(knownImage(u.image,url));
    assert(!knownImage([@"wrong" dataUsingEncoding:NSUTF8StringEncoding],url));
    [NSFileManager.defaultManager removeItemAtURL:receipt error:nil];
    u.count=2; [u program];
    u.count=0; [u program];
    u.count=1; u.uid=@"different"; [u program];
    assert(!u.resets && !u.flashes);
    u.uid=uid; assert([[u program] containsString:@"could not be verified"]);
    u.verify=YES; assert([[u program] containsString:@"Firmware verified"]);
    assert(u.resets==2 && u.flashes==2);
}

static void testBLE(NSData *preview) {
    BadgeBrowser *b=[[BadgeBrowser alloc] initWithFrame:NSMakeRect(0,0,410,490)];
    b.preview=preview;
    BadgeRow *r=[[BadgeRow alloc] initWithFrame:NSMakeRect(0,0,360,144)];
    FakeRadio *radio=[FakeRadio new]; radio.received=[NSMutableData data];
    r.browser=b; r.device=(id)radio; r.writer=(id)[NSObject new];
    [r refresh]; assert(!r.sendButton.enabled);
    r.model=@"BM1144-C"; [r refresh]; assert(r.sendButton.enabled);
    r.pin.stringValue=@"0012"; [r sendPreview:nil];
    assert(radio.received.length==16);
    assert(!memcmp(radio.received.bytes,"0012",4));
    for (NSUInteger i=0;i<preview.length;i+=16) {
        [r peripheral:r.device didWriteValueForCharacteristic:r.writer error:nil];
        assert(radio.received.length==i+32);
    }
    assert(r.job);
    [r peripheral:r.device didWriteValueForCharacteristic:r.writer error:nil];
    assert(!r.job);
    assert(!memcmp((const uint8_t *)radio.received.bytes+16+44,(const uint8_t *)preview.bytes+44,preview.length-44));
    [r sendPreview:nil];
    [r peripheral:r.device didWriteValueForCharacteristic:r.writer error:[NSError errorWithDomain:@"test" code:1 userInfo:nil]];
    assert(!r.job && radio.received.length==preview.length+32);
}

int main(void) {
    @autoreleasepool {
        NSString *summary=nil;
        NSString *columns=BadgeArtwork([NSURL fileURLWithPath:@"../tools/demo.gif"],NO,&summary);
        assert(columns.length>132 && columns.length%264==0 && columns.length<=28*132);
        assert([columns stringByTrimmingCharactersInSet:[NSCharacterSet characterSetWithCharactersInString:@"0"]].length);
        NSString *hex=[[[NSString alloc] initWithData:NSFileHandle.fileHandleWithStandardInput.readDataToEndOfFile encoding:NSUTF8StringEncoding] stringByTrimmingCharactersInSet:NSCharacterSet.whitespaceAndNewlineCharacterSet];
        NSData *preview=BadgePackets(hex);
        assert(preview && !BadgePackets(@"1234"));
        testUSB();
        testBLE(preview);
        printf("USB safeguards, BLE acknowledgements, PIN, and %s passed.\n",summary.UTF8String);
    }
}
