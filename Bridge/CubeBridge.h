#import <Foundation/Foundation.h>
#import <CoreGraphics/CoreGraphics.h>

NS_ASSUME_NONNULL_BEGIN

typedef NS_ENUM(NSInteger, CLBSolveMode) {
    CLBSolveModeKociembaOptimal = 0,
    CLBSolveModeCFOP = 1,
    CLBSolveModeRoux = 2,
    CLBSolveModeCube2x2Optimal = 3,
    CLBSolveModeCube2x2Ortega = 4,
    CLBSolveModeCube2x2CLL = 5
};

typedef NS_ENUM(NSInteger, CLBCrossOption) {
    CLBCrossOptionStandard = 0,
    CLBCrossOptionXCross = 1,
    CLBCrossOptionXXCross = 2,
    CLBCrossOptionXXXCross = 3
};

typedef NS_ENUM(NSInteger, CLBF2LOption) {
    CLBF2LOptionStandard = 0,
    CLBF2LOptionKeyhole = 1,
    CLBF2LOptionMultislotting = 2,
    CLBF2LOptionPseudoSlotting = 3,
    CLBF2LOptionEdgeControl = 4
};

typedef NS_ENUM(NSInteger, CLBLastSlotOption) {
    CLBLastSlotOptionAuto = 0,
    CLBLastSlotOptionWV = 1,
    CLBLastSlotOptionSV = 2,
    CLBLastSlotOptionVLS = 3,
    CLBLastSlotOptionOLS = 4,
    CLBLastSlotOptionVHLS = 5,
    CLBLastSlotOptionZBLS = 6,
    CLBLastSlotOptionCLS = 7
};

typedef NS_ENUM(NSInteger, CLBLastLayerOption) {
    CLBLastLayerOptionOLLPLL = 0,
    CLBLastLayerOptionTwoLookOLLPLL = 1,
    CLBLastLayerOptionCOLLEPLL = 2,
    CLBLastLayerOptionOLLCP = 3,
    CLBLastLayerOptionZBLL = 4,
    CLBLastLayerOptionOneLLL = 5,
    CLBLastLayerOptionTwoGLL = 6,
    CLBLastLayerOptionELL = 7
};

typedef NS_ENUM(NSInteger, CLBColorNeutrality) {
    CLBColorNeutralityFixedWhiteD = 0,
    CLBColorNeutralityWhiteYellow = 1,
    CLBColorNeutralitySixColor = 2
};

@interface CLBSolveOptions : NSObject
@property (nonatomic, assign) CLBSolveMode mode;
@property (nonatomic, assign) CLBCrossOption cross;
@property (nonatomic, assign) CLBF2LOption f2l;
@property (nonatomic, assign) CLBLastSlotOption lastSlot;
@property (nonatomic, assign) CLBLastLayerOption lastLayer;
@property (nonatomic, assign) CLBColorNeutrality colorNeutrality;
@property (nonatomic, assign) NSInteger timeBudgetMs;
@end

@interface CLBSolveStage : NSObject
@property (nonatomic, copy, readonly) NSString *name;
@property (nonatomic, copy, readonly) NSString *detailVi;
@property (nonatomic, copy, readonly) NSArray<NSString *> *moveNames;
@property (nonatomic, copy, readonly) NSArray<NSNumber *> *moveCodes;
@property (nonatomic, assign, readonly) NSInteger htm;
@end

@interface CLBSolveResult : NSObject
@property (nonatomic, assign, readonly) BOOL success;
@property (nonatomic, assign, readonly) BOOL verified;
@property (nonatomic, assign, readonly) BOOL cancelled;
@property (nonatomic, copy, readonly) NSString *errorVi;
@property (nonatomic, copy, readonly) NSArray<CLBSolveStage *> *stages;
@property (nonatomic, copy, readonly) NSArray<NSString *> *allMoveNames;
@property (nonatomic, copy, readonly) NSArray<NSNumber *> *allMoveCodes;
@property (nonatomic, assign, readonly) NSInteger totalHTM;
@property (nonatomic, assign, readonly) NSInteger totalQTM;
@property (nonatomic, assign, readonly) NSInteger ergoCostX100;
@property (nonatomic, assign, readonly) double solveMs;
@end

@interface CLBCancelToken : NSObject
- (void)cancel;
@property (nonatomic, assign, readonly) BOOL isCancelled;
@end

@interface CLBScrambleResult : NSObject
@property (nonatomic, copy, readonly) NSArray<NSNumber *> *stickers;
@property (nonatomic, copy, readonly) NSArray<NSString *> *moveNames;
@end

@interface CLBLabSample : NSObject
@property (nonatomic, assign, readonly) float L;
@property (nonatomic, assign, readonly) float a;
@property (nonatomic, assign, readonly) float b;
- (instancetype)initWithL:(float)L a:(float)a b:(float)b;
@end

@interface CLBScanRecoveryResult : NSObject
@property (nonatomic, assign, readonly) BOOL recovered;
@property (nonatomic, copy, readonly) NSArray<NSNumber *> *stickers;
@property (nonatomic, assign, readonly) NSInteger rotatedFaceCount;
@property (nonatomic, copy, readonly) NSArray<NSNumber *> *faceRotationsCW;
@property (nonatomic, copy, readonly) NSString *diagnosticVi;
@property (nonatomic, copy, readonly) NSString *summaryVi;
@end

@interface CLBSolverEngine : NSObject
- (instancetype)initWithDatabasePath:(nullable NSString *)path NS_DESIGNATED_INITIALIZER;
- (instancetype)init NS_UNAVAILABLE;
- (BOOL)loadDatabaseAtPath:(NSString *)path;
- (void)warmUp;
@property (nonatomic, assign, readonly) BOOL isDatabaseLoaded;
@property (nonatomic, assign, readonly) NSInteger loadedEntryCount;

- (CLBSolveResult *)solve3x3WithStickers:(NSArray<NSNumber *> *)stickers
                                 options:(CLBSolveOptions *)options
                             cancelToken:(nullable CLBCancelToken *)token;

- (CLBSolveResult *)solve2x2WithStickers:(NSArray<NSNumber *> *)stickers
                                 options:(CLBSolveOptions *)options
                             cancelToken:(nullable CLBCancelToken *)token;

- (NSArray<NSNumber *> *)applyMoveCode:(NSInteger)moveCode
                            toStickers:(NSArray<NSNumber *> *)stickers
                                 is2x2:(BOOL)is2x2;

- (NSArray<NSNumber *> *)rotateFaceOnlyAtIndex:(NSInteger)faceIndex
                                       turnsCW:(NSInteger)turnsCW
                                    toStickers:(NSArray<NSNumber *> *)stickers
                                         is2x2:(BOOL)is2x2;

- (nullable NSString *)validateStickers:(NSArray<NSNumber *> *)stickers is2x2:(BOOL)is2x2;

- (CLBScrambleResult *)generateScramble2x2:(BOOL)is2x2 seed:(uint64_t)seed;
@end

@interface CLBVisionEngine : NSObject
- (NSArray<CLBLabSample *> *)extractFaceLabSamplesFromRGBData:(NSData *)rgbData
                                                        width:(NSInteger)width
                                                       height:(NSInteger)height
                                                  bytesPerRow:(NSInteger)bytesPerRow
                                                normalizedROI:(CGRect)roi
                                                     gridSize:(NSInteger)gridSize;

- (float)deltaEFrom:(CLBLabSample *)lhs to:(CLBLabSample *)rhs;

- (CLBScanRecoveryResult *)classifyAndRecover3x3:(NSArray<CLBLabSample *> *)samples54;
- (CLBScanRecoveryResult *)classifyAndRecover2x2:(NSArray<CLBLabSample *> *)samples24;
@end

NS_ASSUME_NONNULL_END
