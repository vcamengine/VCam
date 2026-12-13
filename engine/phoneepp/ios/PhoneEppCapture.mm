// Stage 1 of PhoneE++: AVFoundation delivers BGRA frames; the engine gets their addresses.
#import "PhoneEppCapture.h"

#import "PhoneEppEngine.h"

@interface PhoneEppCapture () <AVCaptureVideoDataOutputSampleBufferDelegate>
@property(nonatomic, strong) PhoneEppEngine* engine;
@property(nonatomic, strong) AVCaptureSession* session;
@property(nonatomic, strong) AVCaptureVideoDataOutput* output;
@property(nonatomic, strong) dispatch_queue_t queue;
@property(nonatomic) NSInteger wanted;
@property(nonatomic, strong) NSMutableArray<CVPixelBufferRef>* collected;
@property(nonatomic, copy, nullable) void (^captureCompletion)(CVPixelBufferRef, NSError*);
@end

@implementation PhoneEppCapture

- (instancetype)initWithEngine:(PhoneEppEngine*)engine {
    self = [super init];
    if (self) {
        _engine = engine;
        _queue = dispatch_queue_create("phoneepp.capture", DISPATCH_QUEUE_SERIAL);
        _collected = [NSMutableArray array];
    }
    return self;
}

- (BOOL)running {
    return self.session != nil && self.session.isRunning;
}

- (BOOL)startWithError:(NSError**)error {
    if (self.session != nil) return YES;
    AVCaptureSession* session = [[AVCaptureSession alloc] init];
    session.sessionPreset = AVCaptureSessionPresetPhoto;

    AVCaptureDevice* device =
            [AVCaptureDevice defaultDeviceWithMediaType:AVMediaTypeVideo];
    if (device == nil) {
        if (error != nullptr) {
            *error = [NSError errorWithDomain:@"PhoneEpp"
                                         code:1
                                     userInfo:@{NSLocalizedDescriptionKey : @"No camera"}];
        }
        return NO;
    }
    AVCaptureDeviceInput* input = [AVCaptureDeviceInput deviceInputWithDevice:device
                                                                            error:error];
    if (input == nil || ![session canAddInput:input]) return NO;
    [session addInput:input];

    AVCaptureVideoDataOutput* output = [[AVCaptureVideoDataOutput alloc] init];
    output.alwaysDiscardsLateVideoFrames = YES;
    // BGRA is what the engine reads; no conversion is done on the way in
    output.videoSettings = @{
        (NSString*)kCVPixelBufferPixelFormatTypeKey : @(kCVPixelFormatType_32BGRA),
        (NSString*)kCVPixelBufferMetalCompatibilityKey : @YES,
    };
    [output setSampleBufferDelegate:self queue:self.queue];
    if (![session canAddOutput:output]) return NO;
    [session addOutput:output];

    self.session = session;
    self.output = output;
    [session startRunning];
    return YES;
}

- (void)stop {
    [self.session stopRunning];
    self.session = nil;
    self.output = nil;
    [self.collected removeAllObjects];
}

- (void)captureBurst:(NSInteger)frames
           completion:(void (^)(CVPixelBufferRef, NSError*))completion {
    if (frames < 1 || frames > 8) {
        completion(nil, [NSError errorWithDomain:@"PhoneEpp"
                                            code:2
                                        userInfo:@{NSLocalizedDescriptionKey : @"Bad count"}]);
        return;
    }
    dispatch_async(self.queue, ^{
        [self.collected removeAllObjects];
        self.wanted = frames;
    });
    self.captureCompletion = completion;
}

// AVFoundation calls this on self.queue.
- (void)captureOutput:(AVCaptureOutput*)output
        didOutputSampleBuffer:(CMSampleBufferRef)sampleBuffer
               fromConnection:(AVCaptureConnection*)connection {
    if (self.wanted < 1 || self.captureCompletion == nil) return;
    CVPixelBufferRef frame = CMSampleBufferGetImageBuffer(sampleBuffer);
    if (frame == nil) return;
    [self.collected addObject:(id)CVPixelBufferRetain(frame)];
    if (self.collected.count < self.wanted) return;

    auto completion = self.captureCompletion;
    self.captureCompletion = nil;
    const NSInteger count = self.wanted;
    self.wanted = 0;

    CVPixelBufferRef first = self.collected.firstObject;
    const size_t width = CVPixelBufferGetWidth(first);
    const size_t height = CVPixelBufferGetHeight(first);
    CVPixelBufferRef merged = nullptr;
    NSDictionary* attributes = @{
        (NSString*)kCVPixelBufferIOSurfacePropertiesKey : @{},
        (NSString*)kCVPixelBufferPixelFormatTypeKey : @(kCVPixelFormatType_32BGRA),
    };
    CVReturn created = CVPixelBufferCreate(kCFAllocatorDefault, width, height,
                                           kCVPixelFormatType_32BGRA,
                                           (CFDictionaryRef)attributes, &merged);
    BOOL ok = NO;
    NSError* error = nil;
    if (created == kCVReturnSuccess) {
        NSInteger report[7] = {};
        ok = [self.engine mergeFrames:self.collected into:merged report:report];
        if (ok) {
            [self.engine finishBuffer:merged report:report];
        } else {
            error = [NSError errorWithDomain:@"PhoneEpp"
                                        code:3
                                    userInfo:@{NSLocalizedDescriptionKey : @"Merge failed"}];
        }
    } else {
        error = [NSError errorWithDomain:@"PhoneEpp"
                                    code:4
                                userInfo:@{NSLocalizedDescriptionKey : @"No output buffer"}];
    }
    for (id buffer in self.collected) CVPixelBufferRelease((CVPixelBufferRef)buffer);
    [self.collected removeAllObjects];
    (void)count;
    completion(ok ? (CVPixelBufferRef)CVPixelBufferRetain(merged) : nil, error);
    if (merged != nullptr) CVPixelBufferRelease(merged);
}

@end
