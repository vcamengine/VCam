#import <Foundation/Foundation.h>
#import <CoreVideo/CoreVideo.h>

NS_ASSUME_NONNULL_BEGIN

/// Stage 2 and 3 of PhoneE++: locks the CVPixelBuffer, passes its pointer, width, height and row
/// bytes to phoneepp::merge / phoneepp::finish, and hands the pixels back untouched otherwise.
@interface PhoneEppEngine : NSObject

/// [strength] 0...100, 60 is the reference look.
- (instancetype)initWithStrength:(NSInteger)strength NS_DESIGNATED_INITIALIZER;
- (instancetype)init NS_UNAVAILABLE;

/// Aligns the frames to the first one, merges them, writes the result into [out] (BGRA).
/// [report] receives frames, dx, dy, noise in tenths, skin in per mille, merge ms, finish ms.
- (BOOL)mergeFrames:(NSArray<CVPixelBufferRef> *)frames
                  into:(CVPixelBufferRef)out
                report:(NSInteger[7])report;

/// Finishes one merged frame in place.
- (BOOL)finishBuffer:(CVPixelBufferRef)buffer report:(NSInteger[7])report;

/// GPU viewfinder tone (the same curve and shoulder, without the local detail). Both buffers must
/// be BGRA and the same size. Returns NO when Metal is unavailable.
- (BOOL)previewTone:(CVPixelBufferRef)source to:(CVPixelBufferRef)destination;

/// True when the Metal tone pass is available and will be used on top of the CPU result.
@property(nonatomic, readonly) BOOL metalAvailable;

@end

NS_ASSUME_NONNULL_END
