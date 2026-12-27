#pragma once
#include <CoreGraphics/CoreGraphics.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdlib.h>

// Metal delivers an opaque BGRA drawable. Average its source pixels directly
// so the glyph masks see the same colors and sampling on the phone and Mac.
static inline uint8_t *tlr_touch_pixels(CGImageRef image) {
    if (!image) return NULL;
    size_t w=CGImageGetWidth(image), h=CGImageGetHeight(image);
    size_t stride=CGImageGetBytesPerRow(image);
    uint8_t *rgb=calloc(720*405,4);
    if (!rgb) return NULL;
    CGBitmapInfo flags=CGImageGetBitmapInfo(image);
    bool bgra=CGImageGetBitsPerPixel(image)==32 && CGImageGetBitsPerComponent(image)==8 &&
        (flags&kCGBitmapByteOrderMask)==kCGBitmapByteOrder32Little &&
        (flags&kCGBitmapAlphaInfoMask)==kCGImageAlphaNoneSkipFirst;
    if (bgra && w && h && stride>=w*4) {
        CFDataRef data=CGDataProviderCopyData(CGImageGetDataProvider(image));
        if (data && (size_t)CFDataGetLength(data)>=h*stride) {
            const uint8_t *src=CFDataGetBytePtr(data);
            for (size_t y=0;y<405;y++) for (size_t x=0;x<720;x++) {
                size_t x0=x*w/720,x1=(x+1)*w/720,y0=y*h/405,y1=(y+1)*h/405;
                if (x1==x0) x1++;
                if (y1==y0) y1++;
                unsigned b=0,g=0,r=0,n=(unsigned)((x1-x0)*(y1-y0));
                for (size_t j=y0;j<y1;j++) for (size_t i=x0;i<x1;i++) {
                    const uint8_t *p=src+j*stride+4*i;
                    b+=p[0]; g+=p[1]; r+=p[2];
                }
                uint8_t *out=rgb+4*(y*720+x);
                out[0]=r/n; out[1]=g/n; out[2]=b/n;
            }
            CFRelease(data);
            return rgb;
        }
        if (data) CFRelease(data);
    }
    CGColorSpaceRef space=CGColorSpaceCreateWithName(kCGColorSpaceSRGB);
    CGContextRef ctx=CGBitmapContextCreate(rgb,720,405,8,720*4,space,
        kCGImageAlphaNoneSkipLast|kCGBitmapByteOrder32Big);
    CGColorSpaceRelease(space);
    if (!ctx) { free(rgb); return NULL; }
    CGContextSetInterpolationQuality(ctx,kCGInterpolationLow);
    CGContextDrawImage(ctx,CGRectMake(0,0,720,405),image);
    CGContextRelease(ctx);
    return rgb;
}
