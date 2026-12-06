#import "CubeBridge.h"

#include "Cube/Cube2x2.hpp"
#include "Cube/CubieCube.hpp"
#include "Cube/FaceletCube.hpp"
#include "Cube/Move.hpp"
#include "Solver/SolvePipeline.hpp"
#include "Vision/ColorClassifier.hpp"
#include "Vision/ColorScience.hpp"
#include "Vision/CubeAutoRecovery.hpp"

#include <array>
#include <atomic>
#include <memory>
#include <random>
#include <vector>

using namespace cubelab;

namespace {

NSString *toNSString(const std::string &s) {
    return [[NSString alloc] initWithBytes:s.data() length:s.size() encoding:NSUTF8StringEncoding] ?: @"";
}

NSString *toNSStringView(std::string_view sv) {
    return [[NSString alloc] initWithBytes:sv.data() length:sv.size() encoding:NSUTF8StringEncoding] ?: @"";
}

SolveOptions toCppOptions(CLBSolveOptions *opts) {
    SolveOptions out;
    out.mode = static_cast<SolveMode>(opts.mode);
    out.cross = static_cast<CrossOption>(opts.cross);
    out.f2l = static_cast<F2LOption>(opts.f2l);
    out.last_slot = static_cast<LastSlotOption>(opts.lastSlot);
    out.last_layer = static_cast<LastLayerOption>(opts.lastLayer);
    out.color_neutrality = static_cast<ColorNeutrality>(opts.colorNeutrality);
    out.time_budget_ms = static_cast<int>(opts.timeBudgetMs > 0 ? opts.timeBudgetMs : 150);
    return out;
}

} // namespace

@implementation CLBSolveOptions
- (instancetype)init {
    self = [super init];
    if (self) {
        _mode = CLBSolveModeCFOP;
        _cross = CLBCrossOptionStandard;
        _f2l = CLBF2LOptionStandard;
        _lastSlot = CLBLastSlotOptionAuto;
        _lastLayer = CLBLastLayerOptionOLLPLL;
        _colorNeutrality = CLBColorNeutralitySixColor;
        _timeBudgetMs = 150;
    }
    return self;
}
@end

@interface CLBSolveStage ()
@property (nonatomic, copy, readwrite) NSString *name;
@property (nonatomic, copy, readwrite) NSString *detailVi;
@property (nonatomic, copy, readwrite) NSArray<NSString *> *moveNames;
@property (nonatomic, copy, readwrite) NSArray<NSNumber *> *moveCodes;
@property (nonatomic, assign, readwrite) NSInteger htm;
@end

@implementation CLBSolveStage
@end

@interface CLBSolveResult ()
@property (nonatomic, assign, readwrite) BOOL success;
@property (nonatomic, assign, readwrite) BOOL verified;
@property (nonatomic, assign, readwrite) BOOL cancelled;
@property (nonatomic, copy, readwrite) NSString *errorVi;
@property (nonatomic, copy, readwrite) NSArray<CLBSolveStage *> *stages;
@property (nonatomic, copy, readwrite) NSArray<NSString *> *allMoveNames;
@property (nonatomic, copy, readwrite) NSArray<NSNumber *> *allMoveCodes;
@property (nonatomic, assign, readwrite) NSInteger totalHTM;
@property (nonatomic, assign, readwrite) NSInteger totalQTM;
@property (nonatomic, assign, readwrite) NSInteger ergoCostX100;
@property (nonatomic, assign, readwrite) double solveMs;
@end

@implementation CLBSolveResult
@end

@implementation CLBCancelToken {
    std::atomic<bool> _flag;
}
- (instancetype)init {
    self = [super init];
    if (self) {
        _flag.store(false, std::memory_order_relaxed);
    }
    return self;
}
- (void)cancel {
    _flag.store(true, std::memory_order_relaxed);
}
- (BOOL)isCancelled {
    return _flag.load(std::memory_order_relaxed) ? YES : NO;
}
- (const std::atomic<bool> *)rawAtomic {
    return &_flag;
}
@end

@interface CLBScrambleResult ()
@property (nonatomic, copy, readwrite) NSArray<NSNumber *> *stickers;
@property (nonatomic, copy, readwrite) NSArray<NSString *> *moveNames;
@end

@implementation CLBScrambleResult
@end

@implementation CLBLabSample
- (instancetype)initWithL:(float)L a:(float)a b:(float)b {
    self = [super init];
    if (self) {
        _L = L;
        _a = a;
        _b = b;
    }
    return self;
}
@end

@interface CLBScanRecoveryResult ()
@property (nonatomic, assign, readwrite) BOOL recovered;
@property (nonatomic, copy, readwrite) NSArray<NSNumber *> *stickers;
@property (nonatomic, assign, readwrite) NSInteger rotatedFaceCount;
@property (nonatomic, copy, readwrite) NSArray<NSNumber *> *faceRotationsCW;
@property (nonatomic, copy, readwrite) NSString *diagnosticVi;
@property (nonatomic, copy, readwrite) NSString *summaryVi;
@end

@implementation CLBScanRecoveryResult
@end

namespace {

CLBSolveResult *wrapResult(const SolveResult &r) {
    CLBSolveResult *out = [[CLBSolveResult alloc] init];
    out.success = r.success ? YES : NO;
    out.verified = r.verified ? YES : NO;
    out.cancelled = r.cancelled ? YES : NO;
    out.errorVi = toNSString(r.error_vi);
    out.totalHTM = static_cast<NSInteger>(r.total_htm);
    out.totalQTM = static_cast<NSInteger>(r.total_qtm);
    out.ergoCostX100 = static_cast<NSInteger>(r.ergo_cost_x100);
    out.solveMs = r.solve_ms;

    NSMutableArray<CLBSolveStage *> *stArr = [NSMutableArray arrayWithCapacity:r.stages.size()];
    for (const auto &st : r.stages) {
        CLBSolveStage *ost = [[CLBSolveStage alloc] init];
        ost.name = toNSString(st.name);
        ost.detailVi = toNSString(st.detail_vi);
        ost.htm = static_cast<NSInteger>(st.htm);
        NSMutableArray<NSString *> *names = [NSMutableArray arrayWithCapacity:st.moves.size()];
        NSMutableArray<NSNumber *> *codes = [NSMutableArray arrayWithCapacity:st.moves.size()];
        for (Move m : st.moves) {
            [names addObject:toNSStringView(move_to_string(m))];
            [codes addObject:@(static_cast<NSInteger>(m))];
        }
        ost.moveNames = names;
        ost.moveCodes = codes;
        [stArr addObject:ost];
    }
    out.stages = stArr;

    NSMutableArray<NSString *> *allNames = [NSMutableArray arrayWithCapacity:r.all_moves.size()];
    NSMutableArray<NSNumber *> *allCodes = [NSMutableArray arrayWithCapacity:r.all_moves.size()];
    for (Move m : r.all_moves) {
        [allNames addObject:toNSStringView(move_to_string(m))];
        [allCodes addObject:@(static_cast<NSInteger>(m))];
    }
    out.allMoveNames = allNames;
    out.allMoveCodes = allCodes;
    return out;
}

} // namespace

@implementation CLBSolverEngine {
    std::unique_ptr<SolvePipeline> _pipeline;
}

- (instancetype)initWithDatabasePath:(nullable NSString *)path {
    self = [super init];
    if (self) {
        _pipeline = std::make_unique<SolvePipeline>();
        if (path != nil && path.length > 0) {
            (void)_pipeline->load_database(std::string([path UTF8String]));
        }
    }
    return self;
}

- (BOOL)loadDatabaseAtPath:(NSString *)path {
    if (!path || path.length == 0) return NO;
    return _pipeline->load_database(std::string([path UTF8String])) ? YES : NO;
}

- (void)warmUp {
    _pipeline->warm_up_engines();
}

- (BOOL)isDatabaseLoaded {
    return _pipeline->is_database_loaded() ? YES : NO;
}

- (NSInteger)loadedEntryCount {
    return static_cast<NSInteger>(_pipeline->database().total_entries());
}

- (CLBSolveResult *)solve3x3WithStickers:(NSArray<NSNumber *> *)stickers
                                 options:(CLBSolveOptions *)options
                             cancelToken:(nullable CLBCancelToken *)token {
    if (stickers.count != 54) {
        CLBSolveResult *err = [[CLBSolveResult alloc] init];
        err.errorVi = @"Khối 3×3 cần đủ 54 sticker.";
        err.stages = @[];
        err.allMoveNames = @[];
        err.allMoveCodes = @[];
        return err;
    }
    FaceletCube fc;
    for (NSUInteger i = 0; i < 54; ++i) {
        fc.stickers[i] = static_cast<uint8_t>([stickers[i] integerValue]);
    }
    const std::atomic<bool> *raw = token ? [token rawAtomic] : nullptr;
    SolveResult res = _pipeline->solve_3x3(fc, toCppOptions(options), raw);
    return wrapResult(res);
}

- (CLBSolveResult *)solve2x2WithStickers:(NSArray<NSNumber *> *)stickers
                                 options:(CLBSolveOptions *)options
                             cancelToken:(nullable CLBCancelToken *)token {
    if (stickers.count != 24) {
        CLBSolveResult *err = [[CLBSolveResult alloc] init];
        err.errorVi = @"Khối 2×2 cần đủ 24 sticker.";
        err.stages = @[];
        err.allMoveNames = @[];
        err.allMoveCodes = @[];
        return err;
    }
    std::array<uint8_t, 24> s{};
    for (NSUInteger i = 0; i < 24; ++i) {
        s[i] = static_cast<uint8_t>([stickers[i] integerValue]);
    }
    CubeDiagnostic diag;
    auto c2 = Cube2x2::from_facelets(s, &diag);
    if (!c2) {
        CLBSolveResult *err = [[CLBSolveResult alloc] init];
        err.errorVi = toNSString(diag.message_vi);
        err.stages = @[];
        err.allMoveNames = @[];
        err.allMoveCodes = @[];
        return err;
    }
    const std::atomic<bool> *raw = token ? [token rawAtomic] : nullptr;
    SolveResult res = _pipeline->solve_2x2(*c2, toCppOptions(options), raw);
    return wrapResult(res);
}

- (NSArray<NSNumber *> *)applyMoveCode:(NSInteger)moveCode
                            toStickers:(NSArray<NSNumber *> *)stickers
                                 is2x2:(BOOL)is2x2 {
    if (moveCode < 0 || moveCode >= kTotalMoveCount) return stickers;
    Move m = static_cast<Move>(moveCode);
    if (is2x2) {
        if (stickers.count != 24) return stickers;
        std::array<uint8_t, 24> s{};
        for (NSUInteger i = 0; i < 24; ++i) s[i] = static_cast<uint8_t>([stickers[i] integerValue]);
        auto c2 = Cube2x2::from_facelets(s);
        if (!c2) return stickers;
        c2->apply_move(m);
        auto out = c2->to_facelets();
        NSMutableArray<NSNumber *> *arr = [NSMutableArray arrayWithCapacity:24];
        for (uint8_t v : out) [arr addObject:@(v)];
        return arr;
    } else {
        if (stickers.count != 54) return stickers;
        FaceletCube fc;
        for (NSUInteger i = 0; i < 54; ++i) fc.stickers[i] = static_cast<uint8_t>([stickers[i] integerValue]);
        fc.apply_move(m);
        NSMutableArray<NSNumber *> *arr = [NSMutableArray arrayWithCapacity:54];
        for (uint8_t v : fc.stickers) [arr addObject:@(v)];
        return arr;
    }
}

- (NSArray<NSNumber *> *)rotateFaceOnlyAtIndex:(NSInteger)faceIndex
                                       turnsCW:(NSInteger)turnsCW
                                    toStickers:(NSArray<NSNumber *> *)stickers
                                         is2x2:(BOOL)is2x2 {
    if (faceIndex < 0 || faceIndex >= 6) return stickers;
    int t = ((static_cast<int>(turnsCW) % 4) + 4) % 4;
    if (is2x2) {
        if (stickers.count != 24) return stickers;
        NSMutableArray<NSNumber *> *arr = [stickers mutableCopy];
        NSInteger base = faceIndex * 4;
        for (int k = 0; k < t; ++k) {
            NSNumber *tmp = arr[base + 2];
            arr[base + 2] = arr[base + 3];
            arr[base + 3] = arr[base + 1];
            arr[base + 1] = arr[base + 0];
            arr[base + 0] = tmp;
        }
        return arr;
    } else {
        if (stickers.count != 54) return stickers;
        FaceletCube fc;
        for (NSUInteger i = 0; i < 54; ++i) fc.stickers[i] = static_cast<uint8_t>([stickers[i] integerValue]);
        fc.rotate_face_only(static_cast<Face>(faceIndex), t);
        NSMutableArray<NSNumber *> *arr = [NSMutableArray arrayWithCapacity:54];
        for (uint8_t v : fc.stickers) [arr addObject:@(v)];
        return arr;
    }
}

- (nullable NSString *)validateStickers:(NSArray<NSNumber *> *)stickers is2x2:(BOOL)is2x2 {
    CubeDiagnostic diag;
    if (is2x2) {
        if (stickers.count != 24) return @"Khối 2×2 cần đủ 24 sticker.";
        std::array<uint8_t, 24> s{};
        for (NSUInteger i = 0; i < 24; ++i) s[i] = static_cast<uint8_t>([stickers[i] integerValue]);
        if (Cube2x2::from_facelets(s, &diag).has_value()) return nil;
        return toNSString(diag.message_vi);
    } else {
        if (stickers.count != 54) return @"Khối 3×3 cần đủ 54 sticker.";
        FaceletCube fc;
        for (NSUInteger i = 0; i < 54; ++i) fc.stickers[i] = static_cast<uint8_t>([stickers[i] integerValue]);
        if (CubieCube::from_facelet(fc, &diag).has_value()) return nil;
        return toNSString(diag.message_vi);
    }
}

- (CLBScrambleResult *)generateScramble2x2:(BOOL)is2x2 seed:(uint64_t)seed {
    std::mt19937_64 rng(seed == 0 ? 0xC0BE1ABULL : seed);
    int len = is2x2 ? 11 : 20;
    uint8_t max_face = is2x2 ? 3 : 6;
    std::vector<Move> moves;
    uint8_t last_f = 255;
    uint8_t prev_f = 255;
    while (static_cast<int>(moves.size()) < len) {
        uint8_t f = static_cast<uint8_t>(rng() % max_face);
        if (f == last_f) continue;
        if (prev_f != 255 && (f % 3) == (last_f % 3) && f == prev_f) continue;
        uint8_t amt = static_cast<uint8_t>(rng() % 3);
        moves.push_back(make_move(f, amt));
        prev_f = last_f;
        last_f = f;
    }

    CLBScrambleResult *res = [[CLBScrambleResult alloc] init];
    NSMutableArray<NSString *> *names = [NSMutableArray arrayWithCapacity:moves.size()];
    for (Move m : moves) [names addObject:toNSStringView(move_to_string(m))];
    res.moveNames = names;

    if (is2x2) {
        Cube2x2 c2 = Cube2x2::solved();
        c2.apply_sequence(moves);
        auto fl = c2.to_facelets();
        NSMutableArray<NSNumber *> *st = [NSMutableArray arrayWithCapacity:24];
        for (uint8_t v : fl) [st addObject:@(v)];
        res.stickers = st;
    } else {
        FaceletCube fc = FaceletCube::solved();
        fc.apply_sequence(moves);
        NSMutableArray<NSNumber *> *st = [NSMutableArray arrayWithCapacity:54];
        for (uint8_t v : fc.stickers) [st addObject:@(v)];
        res.stickers = st;
    }
    return res;
}

@end

@implementation CLBVisionEngine

- (NSArray<CLBLabSample *> *)extractFaceLabSamplesFromRGBData:(NSData *)rgbData
                                                        width:(NSInteger)width
                                                       height:(NSInteger)height
                                                  bytesPerRow:(NSInteger)bytesPerRow
                                                normalizedROI:(CGRect)roi
                                                     gridSize:(NSInteger)gridSize {
    const int n = (gridSize == 2) ? 2 : 3;
    const uint8_t *bytes = static_cast<const uint8_t *>(rgbData.bytes);
    if (!bytes || width <= 0 || height <= 0) {
        return @[];
    }

    int rx = static_cast<int>(roi.origin.x * static_cast<double>(width));
    int ry = static_cast<int>(roi.origin.y * static_cast<double>(height));
    int rw = static_cast<int>(roi.size.width * static_cast<double>(width));
    int rh = static_cast<int>(roi.size.height * static_cast<double>(height));
    int cw = rw / static_cast<int>(n);
    int ch = rh / static_cast<int>(n);

    NSMutableArray<CLBLabSample *> *out = [NSMutableArray arrayWithCapacity:static_cast<NSUInteger>(n * n)];
    for (int r = 0; r < n; ++r) {
        for (int c = 0; c < n; ++c) {
            bool is_center = (n == 3 && r == 1 && c == 1);
            LabColor lab = ColorScience::sample_sticker_cell(
                bytes,
                static_cast<int>(width),
                static_cast<int>(height),
                static_cast<int>(bytesPerRow),
                rx + c * cw,
                ry + r * ch,
                cw,
                ch,
                is_center);
            [out addObject:[[CLBLabSample alloc] initWithL:lab.L a:lab.a b:lab.b]];
        }
    }
    return out;
}

- (float)deltaEFrom:(CLBLabSample *)lhs to:(CLBLabSample *)rhs {
    return ColorScience::delta_e_2000(LabColor{lhs.L, lhs.a, lhs.b}, LabColor{rhs.L, rhs.a, rhs.b});
}

- (CLBScanRecoveryResult *)classifyAndRecover3x3:(NSArray<CLBLabSample *> *)samples54 {
    CLBScanRecoveryResult *out = [[CLBScanRecoveryResult alloc] init];
    if (samples54.count != 54) {
        out.recovered = NO;
        out.diagnosticVi = @"Cần đủ 54 mẫu màu để phân tích khối 3×3.";
        out.summaryVi = out.diagnosticVi;
        out.stickers = @[];
        out.faceRotationsCW = @[@0, @0, @0, @0, @0, @0];
        return out;
    }

    std::array<LabColor, 54> arr{};
    for (NSUInteger i = 0; i < 54; ++i) {
        CLBLabSample *s = samples54[i];
        arr[i] = LabColor{s.L, s.a, s.b};
    }

    auto cls = ColorClassifier::classify_3x3(arr);
    auto rec = CubeAutoRecovery::recover_3x3(cls);

    out.recovered = rec.recovered ? YES : NO;
    out.rotatedFaceCount = static_cast<NSInteger>(rec.rotated_face_count);
    out.diagnosticVi = toNSString(rec.diagnostic.message_vi);
    out.summaryVi = toNSString(rec.summary_vi);

    NSMutableArray<NSNumber *> *st = [NSMutableArray arrayWithCapacity:54];
    for (uint8_t v : rec.cube.stickers) [st addObject:@(v)];
    out.stickers = st;

    NSMutableArray<NSNumber *> *rots = [NSMutableArray arrayWithCapacity:6];
    for (uint8_t r : rec.face_rotations_cw) [rots addObject:@(r)];
    out.faceRotationsCW = rots;
    return out;
}

- (CLBScanRecoveryResult *)classifyAndRecover2x2:(NSArray<CLBLabSample *> *)samples24 {
    CLBScanRecoveryResult *out = [[CLBScanRecoveryResult alloc] init];
    if (samples24.count != 24) {
        out.recovered = NO;
        out.diagnosticVi = @"Cần đủ 24 mẫu màu để phân tích khối 2×2.";
        out.summaryVi = out.diagnosticVi;
        out.stickers = @[];
        out.faceRotationsCW = @[@0, @0, @0, @0, @0, @0];
        return out;
    }

    std::array<LabColor, 24> arr{};
    for (NSUInteger i = 0; i < 24; ++i) {
        CLBLabSample *s = samples24[i];
        arr[i] = LabColor{s.L, s.a, s.b};
    }

    auto cls = ColorClassifier::classify_2x2(arr);
    std::array<uint8_t, 24> healed{};
    CubeDiagnostic diag;
    bool ok = CubeAutoRecovery::recover_2x2(cls, healed, &diag);

    out.recovered = ok ? YES : NO;
    out.rotatedFaceCount = 0;
    out.faceRotationsCW = @[@0, @0, @0, @0, @0, @0];
    out.diagnosticVi = toNSString(diag.message_vi);
    out.summaryVi = ok ? @"Đã nhận diện khối 2×2 hợp lệ." : out.diagnosticVi;

    NSMutableArray<NSNumber *> *st = [NSMutableArray arrayWithCapacity:24];
    for (uint8_t v : healed) [st addObject:@(v)];
    out.stickers = st;
    return out;
}

@end
