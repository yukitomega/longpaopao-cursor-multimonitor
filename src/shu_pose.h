#pragma once

#include "math3d.h"

namespace shu {

enum class BeanId : int {
    Shu      = 0, // 黍泡泡 (Shu Bean)
    Nian     = 1, // 年泡泡 (Nian Bean)
    Dusk     = 2, // 夕泡泡 (Dusk Bean)
    TangTang = 3, // 汤汤 (山团团)
};

enum class FaceExpr : int {
    Default = 0,  // Plush signature half-lidded sage-green eyes + ω mouth (modulated smoothly by eyeOpen!)
    Blink   = 1,  // Closed gentle curved lids + ω mouth
    Happy   = 2,  // Joyful ^ ^ squinting arcs + open :3 mouth with pink tongue (Ref #9)
    Pounce  = 3,  // Scrunched > < eyes + :3 mouth (Ref #11)
    Shock   = 4,  // Wide blank white O O eyes + 3 gloom lines + Δ mouth (Ref #11)
    Sleep   = 5,  // Peaceful curved closed eyes + soft ω mouth + Zzz
};

struct ShuPose {
    // Root body transform (character space: +X char left, +Y up, +Z char front)
    float yaw       = 0.0f;
    float pitch     = 0.0f;
    float roll      = 0.0f;
    float bounceY   = 0.0f;

    // Mochi volume squash & stretch
    float squashY   = 1.0f;
    float stretchXZ = 1.0f;
    float longBean  = 0.0f;

    // Spine & tail secondary motion
    float tailWag    = 0.0f;
    float tailLift   = 0.0f;
    float hornWiggle = 0.0f;

    // 4 stubby yellow feet offsets (dx, dy, dz) in local body space
    Vec3 footFL{0, 0, 0};
    Vec3 footFR{0, 0, 0};
    Vec3 footBL{0, 0, 0};
    Vec3 footBR{0, 0, 0};

    // Face expression & smooth eyelid closure (1.0 = normal default open, 0.0 = gently closed!)
    FaceExpr expr   = FaceExpr::Default;
    float eyeOpen   = 1.0f;
    float lookX     = 0.0f;
    float lookY     = 0.0f;
    float blush     = 0.0f;

    // Comic overlay FX intensities (0..1)
    float fxZzz     = 0.0f;
    float fxHearts  = 0.0f;
    float fxShock   = 0.0f;
    float fxSpark   = 0.0f;
    float fxRainbow = 0.0f;
    float fxPhase   = 0.0f;

    static ShuPose rest() {
        return ShuPose{};
    }

    static ShuPose lerp(const ShuPose& a, const ShuPose& b, float t) {
        ShuPose r;
        r.yaw        = lerpAngle(a.yaw, b.yaw, t);
        r.pitch      = lerpf(a.pitch, b.pitch, t);
        r.roll       = lerpf(a.roll, b.roll, t);
        r.bounceY    = lerpf(a.bounceY, b.bounceY, t);
        r.squashY    = lerpf(a.squashY, b.squashY, t);
        r.stretchXZ  = lerpf(a.stretchXZ, b.stretchXZ, t);
        r.longBean   = lerpf(a.longBean, b.longBean, t);
        r.tailWag    = lerpf(a.tailWag, b.tailWag, t);
        r.tailLift   = lerpf(a.tailLift, b.tailLift, t);
        r.hornWiggle = lerpf(a.hornWiggle, b.hornWiggle, t);
        r.footFL     = lerp3(a.footFL, b.footFL, t);
        r.footFR     = lerp3(a.footFR, b.footFR, t);
        r.footBL     = lerp3(a.footBL, b.footBL, t);
        r.footBR     = lerp3(a.footBR, b.footBR, t);
        // Discrete expression always adopts target pose directly (incremental high-FPS t is ~0.10-0.25!)
        r.expr       = b.expr;
        r.eyeOpen    = lerpf(a.eyeOpen, b.eyeOpen, t);
        r.lookX      = lerpf(a.lookX, b.lookX, t);
        r.lookY      = lerpf(a.lookY, b.lookY, t);
        r.blush      = lerpf(a.blush, b.blush, t);
        r.fxZzz      = lerpf(a.fxZzz, b.fxZzz, t);
        r.fxHearts   = lerpf(a.fxHearts, b.fxHearts, t);
        r.fxShock    = lerpf(a.fxShock, b.fxShock, t);
        r.fxSpark    = lerpf(a.fxSpark, b.fxSpark, t);
        r.fxRainbow  = lerpf(a.fxRainbow, b.fxRainbow, t);
        r.fxPhase    = b.fxPhase;
        return r;
    }
};

} // namespace shu
