#import <Foundation/Foundation.h>

// Returns one 3-digit hex value per LED column, in firmware order.
NSString *BadgeArtwork(NSURL *url, BOOL invert, NSString **summary);
NSData *BadgePackets(NSString *hex);
