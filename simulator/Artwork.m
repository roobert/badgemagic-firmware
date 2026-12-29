#import "Artwork.h"
#import <ImageIO/ImageIO.h>
#import <CoreGraphics/CoreGraphics.h>

NSData *BadgePackets(NSString *hex) {
    const char *s=hex.UTF8String;
    if (!s || hex.length<160 || hex.length>3648 || hex.length%32 ||
        strspn(s,"0123456789abcdef")!=hex.length || ![hex hasPrefix:@"77616e670000"]) return nil;
    NSMutableData *data=[NSMutableData dataWithLength:hex.length/2];
    uint8_t *bytes=data.mutableBytes;
    for (NSUInteger i=0;i<data.length;i++) {
        unsigned byte;
        if (sscanf(s+2*i,"%2x",&byte)!=1) return nil;
        bytes[i]=byte;
    }
    NSUInteger chunks=bytes[16]*256+bytes[17];
    if (!chunks || chunks>160 || ((64+11*chunks+15)/16)*16!=data.length) return nil;
    return data;
}

NSString *BadgeArtwork(NSURL *url, BOOL invert, NSString **summary) {
    CGImageSourceRef src=CGImageSourceCreateWithURL((__bridge CFURLRef)url,NULL);
    if (!src) return nil;
    size_t count=CGImageSourceGetCount(src);
    if (!count) { CFRelease(src); return nil; }
    // A pair of 44-column frames fits exactly in 8-column chunks. An odd
    // animation would otherwise show an extra blank page after the last frame.
    size_t frames=count==1 ? 1 : MIN(28,count+(count%2));
    NSMutableString *hex=[NSMutableString string];
    uint8_t pixels[11][44][4];
    CGColorSpaceRef space=CGColorSpaceCreateDeviceRGB();
    CGContextRef ctx=CGBitmapContextCreate(pixels,44,11,8,44*4,space,
        kCGImageAlphaPremultipliedLast|kCGBitmapByteOrder32Big);
    CGColorSpaceRelease(space);
    if (!ctx) { CFRelease(src); return nil; }
    NSDictionary *options=@{(id)kCGImageSourceCreateThumbnailFromImageAlways:@YES,
                            (id)kCGImageSourceCreateThumbnailWithTransform:@YES,
                            (id)kCGImageSourceThumbnailMaxPixelSize:@512};
    for (size_t i=0;i<frames;i++) {
        size_t index=frames==1 ? 0 : (size_t)llround(i*(count-1.0)/(frames-1));
        CGImageRef image=CGImageSourceCreateThumbnailAtIndex(src,index,(__bridge CFDictionaryRef)options);
        if (!image) { hex=nil; break; }
        CGFloat w=CGImageGetWidth(image), h=CGImageGetHeight(image);
        CGFloat scale=MIN(44/w,11/h);
        w=MAX(1,round(w*scale)); h=MAX(1,round(h*scale));
        CGContextClearRect(ctx,CGRectMake(0,0,44,11));
        CGContextSetInterpolationQuality(ctx,kCGInterpolationHigh);
        CGContextDrawImage(ctx,CGRectMake(floor((44-w)/2),floor((11-h)/2),w,h),image);
        CGImageRelease(image);
        for (int x=0;x<44;x++) {
            unsigned column=0;
            for (int y=0;y<11;y++) {
                uint8_t *p=pixels[y][x];
                unsigned value=MAX(p[0],MAX(p[1],p[2]));
                if ((invert ? p[3]-value : value)>=128) column|=1u<<y;
            }
            [hex appendFormat:@"%03x",column];
        }
    }
    CGContextRelease(ctx);
    CFRelease(src);
    if (hex && summary) *summary=[NSString stringWithFormat:@"%zu frame%@ · %@",frames,frames==1?@"":@"s",url.lastPathComponent];
    return hex;
}
