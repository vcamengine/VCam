#import <Foundation/Foundation.h>
#import <AVFoundation/AVFoundation.h>
#import <CoreVideo/CoreVideo.h>

@class PhoneEppEngine;

NS_ASSUME_NONNULL_BEGIN

/// Stage 1 of PhoneE++: an AVCaptureSession that hands BGRA frames to the engine.
/// The photo itself is a short burst: the frames must reach the engine before the scene moves.
@interface PhoneEppCapture : NSObject

@property(nonatomic, readonly) BOOL running;

- (instancetype)initWithEngine:(PhoneEppEngine *)engine NS_DESIGNATED_INITIALIZER;
- (instancetype)init NS_UNAVAILABLE;

- (BOOL)startWithError:(NSError **)error;
- (void)stop;

/// Takes a burst of [frames] consecutive frames (1...8) and calls back with the merged
/// CVPixelBuffer, or nil and an error if the camera could not deliver.
- (void)captureBurst:(NSInteger)frames
           completion:(void (^)(CVPixelBufferRef _Nullable merged, NSError *_Nullable error))
                          completion;

@end

NS_ASSUME_NONNULL_END
