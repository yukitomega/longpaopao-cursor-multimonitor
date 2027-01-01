#pragma once

#include "shu_pose.h"
#include <cmath>

namespace shu {

enum class ClipId : int {
    Idle = 0,
    Walk,
    Run,
    SkidBrake,   // Leaning back + planting 4 yellow paws when reversing at high speed!
    BrakeSettle, // Soft skid-squash rebound when stopping from walk/run
    Drowsy,      // Heavy blinking, gentle sleepy head nods before lying down
    LieDown,     // Cute wiggle-settle + gradual tuck & flatten into sleep
    Sleep,       // Cozy loaf breathing + Zzz
    WakeUp,      // Arched morning stretch + perk-up hop when woken from sleep
    HappyHop,    // Ref #9 exact joyful nose-up bounce
    ClickBounce, // Left/Right click playful pounce & tap
    DragPush,    // Dragging/sliding belly-lean push
    ScrollRoll,  // Mouse wheel bouncy tumble-nod
    LongStretch, // Ref #10 Panel 2 iconic vertical Long Bean stretch
    Shock,       // Ref #11 startled squash + O O eyes + burst
    Nod,         // Ref #10 Panel 1 cute "嗯。" nod
};

namespace clips {

inline ShuPose evalIdle(float t, float eyeOpen, BeanId bean = BeanId::Shu) {
    ShuPose p = ShuPose::rest();
    if (bean == BeanId::Dusk) {
        // Dusk: introverted aloof shut-in painter — slower meditative breath, slightly tucked chin & half-lidded eyes
        float breath = std::sin(t * 1.85f);
        p.pitch = -0.025f + 0.012f * std::sin(t * 1.1f);
        p.roll = 0.012f * std::sin(t * 1.2f);
        p.squashY = 1.0f + 0.026f * breath;
        p.stretchXZ = 1.0f - 0.014f * breath;
        p.tailWag = 0.11f * std::sin(t * 1.5f);
        p.tailLift = -0.02f + 0.03f * std::sin(t * 1.85f - 0.5f);
        p.hornWiggle = 0.014f * std::sin(t * 1.1f);
        p.expr = FaceExpr::Default;
        p.eyeOpen = eyeOpen * 0.90f;
        p.fxPhase = t;
        return p;
    }
    if (bean == BeanId::Nian) {
        // Nian: cockier chin-up idle with livelier tail flick & confident rhythm
        float breath = std::sin(t * 2.5f);
        p.pitch = 0.055f + 0.020f * std::sin(t * 1.4f);
        p.roll = 0.028f * std::sin(t * 1.9f);
        p.squashY = 1.0f + 0.036f * breath;
        p.stretchXZ = 1.0f - 0.020f * breath;
        p.tailWag = 0.24f * std::sin(t * 2.6f);
        p.tailLift = 0.14f + 0.06f * std::sin(t * 2.5f - 0.4f);
        p.hornWiggle = 0.032f * std::sin(t * 1.8f);
        p.expr = FaceExpr::Default;
        p.eyeOpen = eyeOpen;
        p.fxPhase = t;
        return p;
    }
    float breath = std::sin(t * 2.2f);
    p.squashY = 1.0f + 0.032f * breath;
    p.stretchXZ = 1.0f - 0.018f * breath;
    p.tailWag = 0.14f * std::sin(t * 1.8f);
    p.tailLift = 0.04f * std::sin(t * 2.2f - 0.5f);
    p.hornWiggle = 0.025f * std::sin(t * 1.4f);
    p.expr = FaceExpr::Default;
    p.eyeOpen = eyeOpen;
    p.fxPhase = t;
    return p;
}

// Transition: Idle -> Drowsy (slow heavy eyelids + sleepy nodding bob!)
inline ShuPose evalDrowsy(float u, float t) {
    // u in [0, 1] over ~2.4s
    ShuPose p = ShuPose::rest();
    float breath = std::sin(t * 1.8f);
    // Two gentle sleepy head nods ("dozing off" then catching itself!)
    float nod1 = std::sin(smoothstep(0.10f, 0.50f, u) * PI);
    float nod2 = std::sin(smoothstep(0.55f, 0.95f, u) * PI);
    float droop = nod1 * 0.11f + nod2 * 0.15f;

    p.pitch = -droop;
    p.roll = 0.045f * std::sin(u * TAU);
    p.squashY = lerpf(1.0f, 0.94f, u) - droop * 0.35f + 0.025f * breath;
    p.stretchXZ = lerpf(1.0f, 1.04f, u) + droop * 0.20f;
    p.tailWag = lerpf(0.12f, 0.04f, u) * std::sin(t * 1.3f);
    p.tailLift = lerpf(0.02f, -0.05f, u);
    p.expr = FaceExpr::Default;
    // Heavy eyelids gradually drooping from 0.75 -> 0.12 with soft sleepy bobbing
    p.eyeOpen = clampf(lerpf(0.72f, 0.12f, u) - nod1 * 0.35f - nod2 * 0.35f, 0.05f, 0.85f);
    p.fxPhase = t;
    return p;
}

// Transition: Drowsy -> LieDown (cute nestling wiggle, paws tuck under, body melts down!)
inline ShuPose evalLieDown(float u, float t) {
    // u in [0, 1] over ~1.15s
    ShuPose p = ShuPose::rest();
    float s = smoothstep(0.0f, 1.0f, u);
    // Cute little nestling wiggle in the first half before melting flat
    float wiggle = std::sin(u * PI * 3.0f) * (1.0f - smoothstep(0.45f, 0.90f, u));
    float settleDip = std::sin(u * PI) * 0.05f;

    p.roll = 0.11f * wiggle;
    p.pitch = lerpf(-0.08f, -0.04f, s) - 0.06f * std::sin(u * PI);
    p.squashY = lerpf(0.95f, 0.87f, s) - settleDip;
    p.stretchXZ = lerpf(1.03f, 1.08f, s) + settleDip * 0.7f;

    // Gradually tuck all 4 yellow paws snugly underneath
    p.footFL = lerp3({0, 0, 0}, {-0.03f, 0.025f, -0.025f}, s);
    p.footFR = lerp3({0, 0, 0}, { 0.03f, 0.025f, -0.025f}, s);
    p.footBL = lerp3({0, 0, 0}, {-0.02f, 0.025f,  0.025f}, s);
    p.footBR = lerp3({0, 0, 0}, { 0.02f, 0.025f,  0.025f}, s);

    p.tailWag = 0.10f * wiggle;
    p.tailLift = lerpf(-0.03f, -0.08f, s);
    p.expr = (u > 0.72f) ? FaceExpr::Sleep : FaceExpr::Default;
    p.eyeOpen = lerpf(0.20f, 0.0f, smoothstep(0.0f, 0.65f, u));
    p.fxZzz = smoothstep(0.75f, 1.0f, u) * 0.6f;
    p.fxPhase = t;
    return p;
}

// Transition: Sleep -> WakeUp (Shu: gentle stretch; Nian: instant fiery hop; Dusk: reluctant grumpy slow lift!)
inline ShuPose evalWakeUp(float u, float t, BeanId bean = BeanId::Shu) {
    ShuPose p = ShuPose::rest();
    if (bean == BeanId::Dusk) {
        // Reluctant shut-in painter waking up ("...don't disturb my painting")
        float slump = std::sin(smoothstep(0.0f, 0.45f, u) * PI);
        float rise  = smoothstep(0.35f, 0.95f, u);
        p.bounceY = 0.055f * std::sin(smoothstep(0.45f, 0.92f, u) * PI);
        p.pitch = -0.10f * slump + 0.03f * std::sin(rise * PI);
        p.roll = -0.045f * (1.0f - rise);
        p.squashY = lerpf(0.87f, 1.0f, rise) - 0.05f * slump;
        p.stretchXZ = lerpf(1.08f, 1.0f, rise) + 0.04f * slump;
        p.footFL = {-0.02f * (1.0f - rise), 0.02f * rise, 0.02f * rise};
        p.footFR = { 0.02f * (1.0f - rise), 0.02f * rise, 0.02f * rise};
        p.tailLift = lerpf(-0.08f, 0.04f, rise);
        p.tailWag = 0.10f * std::sin(u * PI * 1.5f);
        if (u < 0.38f) {
            p.expr = FaceExpr::Sleep;
            p.eyeOpen = 0.0f;
        } else {
            p.expr = FaceExpr::Default;
            p.eyeOpen = lerpf(0.15f, 0.90f, smoothstep(0.38f, 0.95f, u));
        }
        p.fxPhase = t;
        return p;
    }
    if (bean == BeanId::Nian) {
        // Snappy fiery bounce right back to full energy!
        float crouch = std::sin(smoothstep(0.0f, 0.25f, u) * PI);
        float hop = std::sin(smoothstep(0.20f, 0.85f, u) * PI);
        p.bounceY = 0.24f * hop;
        p.pitch = -0.10f * crouch + 0.20f * hop;
        p.roll = 0.08f * std::sin(u * TAU) * hop;
        p.squashY = lerpf(0.87f, 1.0f, smoothstep(0.0f, 0.3f, u)) - 0.10f * crouch + 0.13f * hop;
        p.stretchXZ = lerpf(1.08f, 1.0f, smoothstep(0.0f, 0.3f, u)) + 0.08f * crouch - 0.06f * hop;
        p.footFL = { 0.03f * hop, 0.07f * hop, 0.10f * hop};
        p.footFR = {-0.03f * hop, 0.07f * hop, 0.10f * hop};
        p.tailLift = 0.30f * hop;
        p.tailWag = 0.36f * std::sin(u * TAU * 1.5f);
        p.hornWiggle = 0.10f * hop;
        if (u < 0.22f) {
            p.expr = FaceExpr::Sleep;
            p.eyeOpen = 0.0f;
        } else if (u < 0.65f) {
            p.expr = FaceExpr::Happy;
            p.eyeOpen = 0.8f;
        } else {
            p.expr = FaceExpr::Default;
            p.eyeOpen = lerpf(0.80f, 1.0f, smoothstep(0.65f, 0.88f, u));
        }
        p.fxSpark = hop * 0.95f;
        p.fxPhase = t;
        return p;
    }
    // u in [0, 1] over ~0.70s
    // Phase 1 (0..0.48): stretch forward/up, Phase 2 (0.48..1.0): little wake-up hop & settle!
    float stretch = std::sin(smoothstep(0.0f, 0.52f, u) * PI);
    float hop = std::sin(smoothstep(0.45f, 0.92f, u) * PI);

    p.bounceY = 0.14f * hop;
    p.pitch = 0.16f * stretch + 0.08f * hop;
    p.squashY = lerpf(0.87f, 1.0f, smoothstep(0.0f, 0.5f, u)) + 0.10f * stretch + 0.06f * hop;
    p.stretchXZ = lerpf(1.08f, 1.0f, smoothstep(0.0f, 0.5f, u)) - 0.05f * stretch;
    p.footFL = {0.0f, 0.04f * hop, 0.08f * stretch};
    p.footFR = {0.0f, 0.04f * hop, 0.08f * stretch};
    p.tailLift = 0.22f * stretch + 0.10f * hop;
    p.tailWag = 0.25f * std::sin(u * TAU);
    p.hornWiggle = 0.08f * hop;

    if (u < 0.35f) {
        p.expr = FaceExpr::Sleep;
        p.eyeOpen = 0.0f;
    } else if (u < 0.65f) {
        p.expr = FaceExpr::Happy; // Cute squinted morning stretch face!
        p.eyeOpen = 0.5f;
    } else {
        p.expr = FaceExpr::Default;
        p.eyeOpen = smoothstep(0.62f, 0.88f, u);
    }
    p.fxSpark = hop * 0.7f;
    p.fxPhase = t;
    return p;
}

// Mid-chase high-speed reversal skid: leans back, plants stubby yellow paws, braces against inertia!
inline ShuPose evalSkidBrake(float intensity01, float t) {
    ShuPose p = ShuPose::rest();
    float k = clampf(intensity01, 0.25f, 1.0f);
    p.pitch = 0.20f * k; // Lean back cleanly against momentum (no head-shaking roll jitter!)
    p.roll = 0.0f;
    p.squashY = lerpf(1.0f, 0.85f, k);
    p.stretchXZ = lerpf(1.0f, 1.12f, k);
    // Dig all 4 yellow paws forward to brake
    p.footFL = { 0.04f * k, 0.0f, 0.13f * k};
    p.footFR = {-0.04f * k, 0.0f, 0.13f * k};
    p.footBL = { 0.03f * k, 0.0f, 0.07f * k};
    p.footBR = {-0.03f * k, 0.0f, 0.07f * k};
    p.tailLift = 0.22f * k;
    p.tailWag = std::sin(t * 14.0f) * 0.12f * k;
    p.expr = FaceExpr::Pounce;
    p.eyeOpen = 1.0f;
    p.fxPhase = t;
    return p;
}

// Transition: Walk/Run -> Idle (soft momentum skid-squash & elastic rebound!)
inline ShuPose evalBrakeSettle(float u, float strength, float t) {
    // u in [0, 1] over ~0.38s
    ShuPose p = ShuPose::rest();
    float damp = std::exp(-u * 4.2f);
    float osc = std::sin(u * PI * 2.5f) * damp * strength;
    float lean = std::sin(u * PI) * damp * strength;

    p.pitch = -0.14f * lean + 0.05f * osc;
    p.squashY = 1.0f - 0.11f * lean + 0.06f * osc;
    p.stretchXZ = 1.0f + 0.08f * lean - 0.04f * osc;
    p.footFL = {0.0f, 0.0f, 0.07f * lean};
    p.footFR = {0.0f, 0.0f, 0.07f * lean};
    p.tailLift = 0.18f * lean;
    p.tailWag = 0.22f * osc;
    p.expr = FaceExpr::Default;
    p.eyeOpen = 1.0f;
    p.fxPhase = t;
    return p;
}

// Waddling quad-trot (Ref #8)
// Gait cadence as a function of normalized speed. Phase must be integrated over time
// (phase += dt * walkFreq(speed01)), never computed as t * walkFreq(speed01): the latter
// gives d(phase)/dt = freq + t * dfreq/dt, which explodes as uptime t grows and turns
// acceleration/deceleration into gait jitter.
inline float walkFreq(float speed01) {
    return lerpf(5.8f, 10.5f, speed01);
}

inline ShuPose evalWalkPhase(float phase, float t, float speed01, float amp = 1.0f, BeanId bean = BeanId::Shu) {
    ShuPose p = ShuPose::rest();
    float a = clampf(amp, 0.0f, 1.0f);
    float s = std::sin(phase);
    float c = std::cos(phase);
    const bool nian = (bean == BeanId::Nian);
    const bool dusk = (bean == BeanId::Dusk);

    // Nian: cockier bounce & swagger; Dusk: reluctant lower-energy shuffling waddle; Shu: gentle cheerful waddle
    p.roll = (nian ? 0.165f : (dusk ? 0.105f : 0.13f)) * s * a;
    p.bounceY = std::fabs(s) * lerpf(nian ? 0.068f : (dusk ? 0.040f : 0.050f),
                                     nian ? 0.122f : (dusk ? 0.072f : 0.092f), speed01) * a;
    p.pitch = ((nian ? 0.075f : (dusk ? 0.015f : 0.04f)) + (nian ? 0.060f : (dusk ? 0.030f : 0.045f)) * std::fabs(c)) * a;
    p.squashY = 1.0f + (nian ? 0.072f : (dusk ? 0.044f : 0.055f)) * (std::fabs(s) - 0.5f) * a;
    p.stretchXZ = 1.0f - (nian ? 0.036f : (dusk ? 0.022f : 0.028f)) * (std::fabs(s) - 0.5f) * a;

    float stepZ = (nian ? 0.125f : (dusk ? 0.095f : 0.11f)) * a;
    float stepY = (nian ? 0.080f : (dusk ? 0.052f : 0.065f)) * a;
    float aLift = std::max(0.0f, s);
    float bLift = std::max(0.0f, -s);
    p.footFL = {0.0f, aLift * stepY,  c * stepZ};
    p.footBR = {0.0f, aLift * stepY,  c * stepZ};
    p.footFR = {0.0f, bLift * stepY, -c * stepZ};
    p.footBL = {0.0f, bLift * stepY, -c * stepZ};

    p.tailWag = (nian ? -0.44f : (dusk ? -0.22f : -0.32f)) * std::sin(phase - 0.65f) * lerpf(0.35f, 1.0f, a);
    p.tailLift = ((nian ? 0.16f : (dusk ? 0.04f : 0.08f)) + (nian ? 0.09f : (dusk ? 0.04f : 0.06f)) * std::fabs(s)) * a;
    p.hornWiggle = (nian ? 0.055f : (dusk ? 0.032f : 0.045f)) * s * a;
    p.expr = FaceExpr::Default;
    p.eyeOpen = dusk ? 0.90f : 1.0f;
    p.fxPhase = t;
    return p;
}

// Convenience wrapper for fixed-speed callers (preview sheet): constant freq -> no drift.
inline ShuPose evalWalk(float t, float speed01, BeanId bean = BeanId::Shu) {
    return evalWalkPhase(t * walkFreq(speed01), t, speed01, 1.0f, bean);
}

// Airborne zoomie (Shu: pastel rainbow dash; Nian: fiery jet charge; Dusk: ink-wash brush hover-glide!)
inline ShuPose evalRun(float t, BeanId bean = BeanId::Shu) {
    ShuPose p = ShuPose::rest();
    const bool nian = (bean == BeanId::Nian);
    const bool dusk = (bean == BeanId::Dusk);
    float ph = t * (nian ? 16.0f : (dusk ? 13.0f : 14.5f));
    float hop = std::fabs(std::sin(ph * 0.5f));
    p.bounceY = (nian ? 0.15f : (dusk ? 0.14f : 0.12f)) + (nian ? 0.17f : (dusk ? 0.10f : 0.14f)) * hop;
    p.pitch = (nian ? -0.15f : (dusk ? -0.13f : -0.10f)) + (nian ? 0.14f : (dusk ? 0.09f : 0.12f)) * std::sin(ph * 0.5f);
    p.roll = (nian ? 0.12f : (dusk ? 0.07f : 0.09f)) * std::sin(ph * 0.5f);
    p.squashY = 0.93f + (nian ? 0.10f : (dusk ? 0.06f : 0.08f)) * hop;
    p.stretchXZ = 1.08f - 0.04f * hop;

    float f1 = std::sin(ph), f2 = std::cos(ph);
    p.footFL = { 0.03f, 0.05f + 0.05f * f1,  0.09f * f2};
    p.footFR = {-0.03f, 0.05f - 0.05f * f1, -0.09f * f2};
    p.footBL = { 0.02f, 0.06f - 0.05f * f1, -0.11f + 0.06f * f2};
    p.footBR = {-0.02f, 0.06f + 0.05f * f1, -0.11f - 0.06f * f2};

    p.tailWag = (nian ? 0.34f : (dusk ? 0.20f : 0.25f)) * std::sin(ph * 0.5f - 0.5f);
    p.tailLift = (nian ? 0.04f : (dusk ? -0.02f : -0.06f)) + (nian ? 0.09f : (dusk ? 0.04f : 0.08f)) * hop;
    p.expr = dusk ? FaceExpr::Pounce : FaceExpr::Happy;
    p.eyeOpen = 1.0f;
    p.fxRainbow = 1.0f;
    p.fxPhase = t;
    return p;
}

// Joyful Hop (Shu: gentle hearts; Nian: fiery double-bounce + fang; Dusk: shy tsundere bounce + floating Freelings!)
inline ShuPose evalHappyHop(float t, BeanId bean = BeanId::Shu) {
    ShuPose p = ShuPose::rest();
    const bool nian = (bean == BeanId::Nian);
    const bool dusk = (bean == BeanId::Dusk);
    float ph = t * (nian ? 7.8f : (dusk ? 6.0f : 6.8f));
    float arc = std::fabs(std::sin(ph));
    p.bounceY = (nian ? 0.07f : (dusk ? 0.04f : 0.05f)) + (nian ? 0.26f : (dusk ? 0.17f : 0.22f)) * arc;
    p.pitch = (nian ? 0.30f : (dusk ? 0.18f : 0.26f)) + (dusk ? 0.08f : 0.10f) * arc;
    p.roll = (nian ? 0.12f : (dusk ? 0.09f : 0.07f)) * std::sin(ph * 0.5f);
    p.squashY = lerpf(nian ? 0.86f : (dusk ? 0.90f : 0.88f), nian ? 1.12f : (dusk ? 1.07f : 1.09f), arc);
    p.stretchXZ = lerpf(nian ? 1.08f : (dusk ? 1.05f : 1.07f), nian ? 0.94f : (dusk ? 0.96f : 0.95f), arc);

    float kick = std::sin(ph * 2.0f);
    p.footFL = { 0.01f, (nian ? 0.07f : 0.05f) * arc,  0.06f + (nian ? 0.04f : 0.03f) * kick};
    p.footFR = {-0.01f, (nian ? 0.07f : 0.05f) * arc,  0.06f - (nian ? 0.04f : 0.03f) * kick};
    p.footBL = { 0.01f, 0.05f * arc, -0.02f - 0.02f * kick};
    p.footBR = {-0.01f, 0.05f * arc, -0.02f + 0.02f * kick};

    p.tailWag = (nian ? 0.48f : (dusk ? 0.28f : 0.36f)) * std::sin(ph);
    p.tailLift = (nian ? 0.24f : (dusk ? 0.12f : 0.16f)) + (nian ? 0.12f : 0.10f) * arc;
    p.hornWiggle = (nian ? 0.09f : (dusk ? 0.05f : 0.07f)) * arc;
    p.expr = FaceExpr::Happy;
    p.eyeOpen = 1.0f;
    p.blush = dusk ? 0.55f : 0.45f;
    p.fxHearts = 1.0f;
    p.fxPhase = t;
    return p;
}

inline ShuPose evalClickBounce(float u, float t, BeanId bean = BeanId::Shu) {
    ShuPose p = ShuPose::rest();
    const bool nian = (bean == BeanId::Nian);
    const bool dusk = (bean == BeanId::Dusk);
    float peak = std::sin(clampf(u, 0.0f, 1.0f) * PI);
    float squish = std::sin(clampf(u, 0.0f, 1.0f) * TAU);
    p.bounceY = (nian ? 0.30f : (dusk ? 0.19f : 0.24f)) * peak;
    p.pitch = (nian ? -0.22f : (dusk ? -0.14f : -0.18f)) * peak + (nian ? 0.15f : 0.14f) * std::max(0.0f, squish);
    p.roll = nian ? (0.11f * std::sin(clampf(u, 0.0f, 1.0f) * PI)) : 0.0f;
    p.squashY = 1.0f + (nian ? 0.19f : (dusk ? 0.13f : 0.16f)) * peak - 0.14f * std::max(0.0f, -squish);
    p.stretchXZ = 1.0f - 0.08f * peak + 0.10f * std::max(0.0f, -squish);

    const float pawY = (nian ? 0.13f : 0.12f) * peak;
    const float pawZ = (nian ? 0.19f : 0.18f) * peak;
    p.footFL = { 0.04f * peak, pawY, pawZ};
    p.footFR = {-0.04f * peak, pawY, pawZ};
    p.footBL = { 0.02f * peak, 0.04f * peak, -0.06f * peak};
    p.footBR = {-0.02f * peak, 0.04f * peak, -0.06f * peak};

    p.tailLift = (nian ? 0.36f : (dusk ? 0.20f : 0.28f)) * peak;
    p.tailWag = (nian ? 0.42f : (dusk ? 0.22f : 0.30f)) * std::sin(u * TAU);
    p.expr = FaceExpr::Pounce;
    p.eyeOpen = 1.0f;
    p.fxSpark = peak;
    p.fxPhase = t;
    return p;
}

inline ShuPose evalDragPush(float t) {
    ShuPose p = ShuPose::rest();
    float w = std::sin(t * 11.0f);
    p.pitch = -0.16f;
    p.roll = 0.06f * w;
    p.squashY = 0.90f + 0.03f * std::fabs(w);
    p.stretchXZ = 1.08f;
    p.footFL = { 0.02f, 0.06f, 0.15f + 0.03f * w};
    p.footFR = {-0.02f, 0.06f, 0.15f - 0.03f * w};
    p.footBL = { 0.02f, 0.01f, -0.08f - 0.03f * w};
    p.footBR = {-0.02f, 0.01f, -0.08f + 0.03f * w};
    p.tailLift = 0.30f;
    p.tailWag = 0.22f * w;
    p.expr = FaceExpr::Pounce;
    p.eyeOpen = 1.0f;
    p.fxPhase = t;
    return p;
}

inline ShuPose evalScrollRoll(float u, float dir, float t) {
    ShuPose p = ShuPose::rest();
    float s = std::sin(clampf(u, 0.0f, 1.0f) * PI);
    p.bounceY = 0.16f * s;
    p.pitch = dir * 0.42f * std::sin(u * TAU);
    p.squashY = 1.0f - 0.14f * s;
    p.stretchXZ = 1.0f + 0.10f * s;
    p.tailLift = 0.25f * s;
    p.expr = FaceExpr::Pounce;
    p.eyeOpen = 1.0f;
    p.fxPhase = t;
    return p;
}

inline ShuPose evalLongStretch(float u, float t, BeanId bean = BeanId::Shu) {
    ShuPose p = ShuPose::rest();
    const bool nian = (bean == BeanId::Nian);
    const bool dusk = (bean == BeanId::Dusk);
    // Cute crouch anticipation (0..0.10) -> smooth stretch up (0.10..0.28) -> hold -> bouncy settle!
    float antic = std::sin(smoothstep(0.0f, 0.12f, u) * PI);
    float rise  = smoothstep(0.08f, 0.28f, u);
    float fall  = 1.0f - smoothstep(0.74f, 0.94f, u);
    float land  = std::sin(smoothstep(0.88f, 1.0f, u) * PI);
    float amt   = rise * fall;
    float sway  = std::sin(t * 4.5f) * (nian ? 0.075f : (dusk ? 0.032f : 0.06f)) * amt;

    p.longBean = amt;
    p.roll = sway;
    if (nian) {
        // Nian LongBean (Ref 171521): proud slightly downward smug stare + cocky chest-paw swagger!
        p.pitch = -0.085f * amt;
        p.eyeOpen = lerpf(1.0f, 0.94f, amt);
        p.tailLift = 0.14f * amt;
    } else if (dusk) {
        // Dusk LongBean: unimpressed reluctant scroll-stretch ("...stop pulling me")
        p.pitch = -0.03f * amt;
        p.eyeOpen = lerpf(0.90f, 0.84f, amt);
        p.tailLift = 0.04f * amt;
    }
    p.squashY = 1.0f - 0.12f * antic - 0.09f * land + 0.04f * std::sin(t * 6.0f) * amt;
    p.stretchXZ = 1.0f + 0.08f * antic + 0.06f * land;
    p.tailWag = (nian ? 0.20f : (dusk ? 0.06f : 0.12f)) * std::sin(t * 3.0f);
    p.expr = FaceExpr::Default;
    if (!nian && !dusk) p.eyeOpen = 1.0f;
    p.fxSpark = smoothstep(0.14f, 0.28f, u) * (1.0f - smoothstep(0.28f, 0.50f, u));
    p.fxPhase = t;
    return p;
}

inline ShuPose evalShock(float u, float t, BeanId bean = BeanId::Shu) {
    ShuPose p = ShuPose::rest();
    const bool nian = (bean == BeanId::Nian);
    const bool dusk = (bean == BeanId::Dusk);
    float decay = 1.0f - smoothstep(0.70f, 1.0f, u);
    float shiver = std::sin(t * (nian ? 48.0f : (dusk ? 46.0f : 42.0f))) * (nian ? 0.068f : (dusk ? 0.062f : 0.055f)) * decay;

    if (nian) {
        float pop = std::sin(smoothstep(0.0f, 0.28f, u) * PI);
        p.bounceY = 0.16f * pop;
    } else if (dusk) {
        // Dusk Ref 213026: startled little recoil hop with raised stubby teal front paws!
        float hop = std::sin(smoothstep(0.0f, 0.35f, u) * PI);
        p.bounceY = 0.09f * hop;
    }
    p.squashY = lerpf(1.0f, nian ? 0.75f : (dusk ? 0.80f : 0.78f), decay);
    p.stretchXZ = lerpf(1.0f, nian ? 1.20f : (dusk ? 1.16f : 1.18f), decay);
    p.roll = shiver;
    p.pitch = (dusk ? 0.08f : -0.06f) * decay;
    if (dusk) {
        p.footFL = { 0.10f * decay, 0.14f * decay,  0.14f * decay};
        p.footFR = {-0.10f * decay, 0.14f * decay,  0.14f * decay};
    } else {
        p.footFL = { 0.09f * decay, 0.0f,  0.07f * decay};
        p.footFR = {-0.09f * decay, 0.0f,  0.07f * decay};
    }
    p.footBL = { 0.08f * decay, 0.0f, -0.06f * decay};
    p.footBR = {-0.08f * decay, 0.0f, -0.06f * decay};
    p.tailLift = (nian ? 0.34f : (dusk ? 0.30f : 0.25f)) * decay;
    p.tailWag = shiver * (nian ? 4.2f : 4.0f);
    p.expr = FaceExpr::Shock;
    p.eyeOpen = 1.0f;
    p.fxShock = decay;
    p.fxPhase = t;
    return p;
}

inline ShuPose evalSleep(float t, BeanId bean = BeanId::Shu) {
    ShuPose p = ShuPose::rest();
    const bool nian = (bean == BeanId::Nian);
    const bool dusk = (bean == BeanId::Dusk);
    float breath = std::sin(t * (nian ? 1.35f : (dusk ? 1.25f : 1.45f)));
    p.squashY = 0.87f + 0.038f * breath;
    p.stretchXZ = 1.08f - 0.022f * breath;
    p.pitch = -0.04f;
    // Nian leans onto chili pillow; Dusk curls cozily against rolled ink-painting scroll!
    if (nian) {
        p.roll = -0.085f + 0.015f * breath;
    } else if (dusk) {
        p.roll = -0.065f + 0.012f * breath;
    }
    p.footFL = {-0.03f, 0.025f, -0.025f};
    p.footFR = { 0.03f, 0.025f, -0.025f};
    p.footBL = {-0.02f, 0.025f,  0.025f};
    p.footBR = { 0.02f, 0.025f,  0.025f};
    p.tailWag = (nian ? 0.09f : (dusk ? 0.04f : 0.06f)) * std::sin(t * 0.9f);
    p.tailLift = -0.08f;
    p.expr = FaceExpr::Sleep;
    p.eyeOpen = 0.0f;
    p.fxZzz = 1.0f;
    p.fxPhase = t;
    return p;
}

inline ShuPose evalNod(float u, float t, BeanId bean = BeanId::Shu) {
    ShuPose p = ShuPose::rest();
    if (bean == BeanId::Dusk) {
        // Cool brief painter's nod ("...fine, whatever") with half-lidded aloof eyes
        float nod = std::sin(clampf(u, 0.0f, 1.0f) * PI);
        p.pitch = -0.15f * nod + 0.02f * (1.0f - nod);
        p.squashY = 1.0f - 0.08f * nod;
        p.stretchXZ = 1.0f + 0.04f * nod;
        p.footFL = {-0.02f, 0.03f * nod, 0.02f};
        p.footFR = { 0.02f, 0.03f * nod, 0.02f};
        p.tailLift = 0.06f * nod;
        p.expr = FaceExpr::Default;
        p.eyeOpen = 0.88f - 0.25f * nod;
        p.fxSpark = nod * 0.38f;
        p.fxPhase = t;
        return p;
    }
    if (bean == BeanId::Nian) {
        // Confident brisk double-nod ("leave it to me!") with smug narrowed eyes
        float s2 = std::fabs(std::sin(clampf(u, 0.0f, 1.0f) * PI * 2.0f));
        p.pitch = -0.20f * s2 + 0.09f * (1.0f - s2);
        p.squashY = 1.0f - 0.10f * s2;
        p.stretchXZ = 1.0f + 0.06f * s2;
        p.footFL = {-0.02f, 0.05f * s2, 0.04f};
        p.footFR = { 0.02f, 0.05f * s2, 0.04f};
        p.tailLift = 0.24f * s2 + 0.10f;
        p.tailWag = 0.22f * std::sin(u * TAU);
        p.expr = FaceExpr::Default;
        p.eyeOpen = 0.78f - 0.22f * s2;
        p.fxSpark = s2 * 0.45f;
        p.fxPhase = t;
        return p;
    }
    float nod = std::sin(clampf(u, 0.0f, 1.0f) * PI);
    p.pitch = -0.18f * nod + 0.06f * (1.0f - nod);
    p.squashY = 1.0f - 0.11f * nod;
    p.stretchXZ = 1.0f + 0.06f * nod;
    p.footFL = {-0.03f, 0.04f * nod, 0.03f};
    p.footFR = { 0.03f, 0.04f * nod, 0.03f};
    p.tailLift = 0.12f * nod;
    p.expr = FaceExpr::Default;
    p.eyeOpen = 1.0f - 0.35f * nod;
    p.fxPhase = t;
    return p;
}

} // namespace clips
} // namespace shu
