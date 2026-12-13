// PhoneE++'s iOS bridges. Stage 2 only passes the locked address through; all processing happens
// in engine/phoneepp/phoneepp.cpp. The Metal pass is the GPU viewfinder: the still photo itself
// is finished on the CPU path, which also does the guided filter, the chroma and the skin guard.
#import "PhoneEppEngine.h"

#import <CoreVideo/CoreVideo.h>
#import <Metal/Metal.h>

#include "phoneepp.h"

@interface PhoneEppEngine ()
@property(nonatomic, strong, nullable) id<MTLDevice> device;
@property(nonatomic, strong, nullable) id<MTLComputePipelineState> previewTonePipeline;
@end

@implementation PhoneEppEngine {
    NSInteger _strength;
}

- (instancetype)initWithStrength:(NSInteger)strength {
    self = [super init];
    if (self) {
        _strength = MAX(0, MIN(100, strength));
        _device = MTLCreateSystemDefaultDevice();
        if (_device != nil) {
            NSError* error = nil;
            id<MTLLibrary> library = [_device newDefaultLibrary];
            if (library != nil) {
                _previewTonePipeline =
                        [_device newComputePipelineStateWithFunction:
                                         [library newFunctionWithName:@"phoneepp_preview_tone"]
                                                                  error:&error];
            }
            if (_previewTonePipeline == nil) {
                NSLog(@"PhoneEpp: Metal tone pass unavailable: %@", error);
            }
        }
    }
    return self;
}

- (BOOL)metalAvailable {
    return self.previewTonePipeline != nil;
}

// A BGRA buffer is what AVFoundation gives us; anything else means the caller did not convert.
static BOOL describe(CVPixelBufferRef buffer, phoneepp::Image* image) {
    if (buffer == nil) return NO;
    if (CVPixelBufferGetPixelFormatType(buffer) != kCVPixelFormatType_32BGRA) return NO;
    if (CVPixelBufferLockBaseAddress(buffer, 0) != kCVReturnSuccess) return NO;
    image->pixels = static_cast<const uint8_t*>(CVPixelBufferGetBaseAddress(buffer));
    image->width = static_cast<int>(CVPixelBufferGetWidth(buffer));
    image->height = static_cast<int>(CVPixelBufferGetHeight(buffer));
    image->stride = static_cast<int>(CVPixelBufferGetBytesPerRow(buffer));
    return image->pixels != nullptr && image->width > 0 && image->height > 0;
}

- (BOOL)mergeFrames:(NSArray<CVPixelBufferRef>*)frames
                  into:(CVPixelBufferRef)out
                report:(NSInteger[7])report {
    const NSUInteger count = frames.count;
    if (count < 1 || count > 8) return NO;
    phoneepp::Image images[8] = {};
    for (NSUInteger i = 0; i < count; i++) {
        if (!describe(frames[i], &images[i])) {
            for (NSUInteger j = 0; j <= i; j++) CVPixelBufferUnlockBaseAddress(frames[j], 0);
            return NO;
        }
    }
    phoneepp::Image destinationImage{};
    if (!describe(out, &destinationImage)) {
        for (NSUInteger j = 0; j < count; j++) CVPixelBufferUnlockBaseAddress(frames[j], 0);
        return NO;
    }
    (void)destinationImage;
    CVPixelBufferUnlockBaseAddress(out, 0);

    const int width = images[0].width;
    const int height = images[0].height;
    for (NSUInteger i = 0; i < count; i++) {
        if (images[i].width != width || images[i].height != height) {
            for (NSUInteger j = 0; j < count; j++) CVPixelBufferUnlockBaseAddress(frames[j], 0);
            return NO;
        }
    }
    if (CVPixelBufferLockBaseAddress(out, 0) != kCVReturnSuccess) {
        for (NSUInteger j = 0; j < count; j++) CVPixelBufferUnlockBaseAddress(frames[j], 0);
        return NO;
    }
    auto* destination = static_cast<uint8_t*>(CVPixelBufferGetBaseAddress(out));
    const int destinationStride = static_cast<int>(CVPixelBufferGetBytesPerRow(out));

    phoneepp::Params params{};
    params.strength = static_cast<int>(_strength);
    phoneepp::Report result{};
    const bool ok = phoneepp::merge(images, static_cast<int>(count), destination,
                                    destinationStride, params, &result);
    CVPixelBufferUnlockBaseAddress(out, 0);
    for (NSUInteger j = 0; j < count; j++) CVPixelBufferUnlockBaseAddress(frames[j], 0);

    if (report != nullptr) {
        report[0] = result.frames;
        report[1] = result.dx;
        report[2] = result.dy;
        report[3] = static_cast<NSInteger>(result.noise * 10.f + 0.5f);
        report[4] = result.skinPermille;
        report[5] = result.mergeMs;
        report[6] = result.finishMs;
    }
    return ok;
}

- (BOOL)finishBuffer:(CVPixelBufferRef)buffer report:(NSInteger[7])report {
    phoneepp::Image image{};
    if (!describe(buffer, &image)) return NO;
    phoneepp::Params params{};
    params.strength = static_cast<int>(_strength);
    const phoneepp::Report result = phoneepp::finish(
            const_cast<uint8_t*>(image.pixels), image.width, image.height, image.stride, params);
    CVPixelBufferUnlockBaseAddress(buffer, 0);
    if (report != nullptr) {
        report[0] = result.frames;
        report[1] = result.dx;
        report[2] = result.dy;
        report[3] = static_cast<NSInteger>(result.noise * 10.f + 0.5f);
        report[4] = result.skinPermille;
        report[5] = result.mergeMs;
        report[6] = result.finishMs;
    }
    return YES;
}

// GPU viewfinder tone: same curve and shoulder as the CPU finishing stage, without the local
// detail, so it stays well under a millisecond for a preview-size texture.
- (BOOL)previewTone:(CVPixelBufferRef)source to:(CVPixelBufferRef)destination {
    if (![self metalAvailable] || source == nil || destination == nil) return NO;
    const size_t width = CVPixelBufferGetWidth(source);
    const size_t height = CVPixelBufferGetHeight(source);
    if (CVPixelBufferGetWidth(destination) != width ||
        CVPixelBufferGetHeight(destination) != height) {
        return NO;
    }

    CVMetalTextureCacheRef cache = nullptr;
    if (CVMetalTextureCacheCreate(kCFAllocatorDefault, nullptr, self.device, nullptr, &cache) !=
        kCVReturnSuccess) {
        return NO;
    }
    CVMetalTextureRef inputTexture = nullptr;
    CVMetalTextureRef outputTexture = nullptr;
    const bool madeInput = CVMetalTextureCacheCreateTextureFromImage(
                                   kCFAllocatorDefault, cache, source, nullptr,
                                   MTLPixelFormatBGRA8Unorm, width, height, 0,
                                   &inputTexture) == kCVReturnSuccess;
    const bool madeOutput = CVMetalTextureCacheCreateTextureFromImage(
                                    kCFAllocatorDefault, cache, destination, nullptr,
                                    MTLPixelFormatBGRA8Unorm, width, height, 0,
                                    &outputTexture) == kCVReturnSuccess;
    BOOL ok = NO;
    id<MTLCommandQueue> queue = [self.device newCommandQueue];
    id<MTLCommandBuffer> command = [queue commandBuffer];
    if (madeInput && madeOutput && command != nil) {
        id<MTLTexture> input = CVMetalTextureGetTexture(inputTexture);
        id<MTLTexture> output = CVMetalTextureGetTexture(outputTexture);
        id<MTLComputeCommandEncoder> encoder = [command computeCommandEncoder];
        encoder.label = @"PhoneEpp preview tone";
        [encoder setComputePipelineState:self.previewTonePipeline];
        [encoder setTexture:input atIndex:0];
        [encoder setTexture:output atIndex:1];
        float strength = _strength / 100.f;
        [encoder setBytes:&strength length:sizeof(strength) atIndex:0];
        const NSUInteger threads = 16;
        [encoder dispatchThreads:MTLSizeMake(width, height, 1)
              threadsPerThreadgroup:MTLSizeMake(threads, threads, 1)];
        [encoder endEncoding];
        [command commit];
        [command waitUntilCompleted];
        ok = command.status == MTLCommandBufferStatusCompleted;
    }
    if (inputTexture) CFRelease(inputTexture);
    if (outputTexture) CFRelease(outputTexture);
    CVMetalTextureCacheFlush(cache, 0);
    CFRelease(cache);
    return ok;
}

@end
