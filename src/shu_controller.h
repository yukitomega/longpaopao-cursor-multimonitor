#pragma once

#include "shu_clips.h"
#include <cmath>

namespace shu {

enum class SpeedMode : int {
    Normal = 0, // Classic gentle chase speed
    Turbo  = 1, // Time-based turbo boost acceleration across screen
};

struct InputState {
    float cursorX = 0.0f;
    float cursorY = 0.0f;
    bool leftDown = false;
    bool leftClicked = false;
    bool rightClicked = false;
    bool middleClicked = false;
    float scrollDelta = 0.0f;
};

// DPI scale of the monitor the pet stands on. Only switches once the pet is comfortably
// inside the other monitor (16 px hysteresis), preventing size flicker along monitor seams.
template <class DpiAt>
float settleDpi(float current, float x, float y, DpiAt dpiAt) {
    constexpr float MARGIN = 16.0f;
    float next = dpiAt(x, y);
    if (next == current) return current;
    bool inside = dpiAt(x - MARGIN, y) == next && dpiAt(x + MARGIN, y) == next &&
                  dpiAt(x, y - MARGIN) == next && dpiAt(x, y + MARGIN) == next;
    return inside ? next : current;
}

class ShuController {
public:
    float posX = 400.0f;
    float posY = 400.0f;
    float velX = 0.0f;
    float velY = 0.0f;
    float facingYaw = 0.42f;

    ClipId activeClip = ClipId::Idle;
    ShuPose currentPose = ShuPose::rest();

    void reset(float x, float y) {
        posX = x - 56.0f;
        posY = y + 24.0f;
        velX = velY = 0.0f;
        lastCurX_ = x;
        lastCurY_ = y;
        smoothCurX_ = x;
        smoothCurY_ = y;
        idleTimer_ = 0.0f;
        chaseTime_ = 0.0f;
        dragHoldTimer_ = 0.0f;
        turnDirLock_ = 0;
        walkPhase_ = 0.0f;
        zoomingLatch_ = false;
        sleepStage_ = SleepStage::Awake;
        currentPose = ShuPose::rest();
        currentPose.yaw = facingYaw;
    }

    void triggerDemo(ClipId clip, float duration = 2.6f) {
        if (clip == ClipId::Sleep) {
            // Trigger full natural Drowsy -> LieDown -> Sleep sequence!
            demoTimer_ = 0.0f;
            idleTimer_ = 6.8f;
            sleepStage_ = SleepStage::Drowsy;
            stageTimer_ = 0.0f;
            return;
        }
        wakeIfSleeping();
        demoClip_ = clip;
        demoTimer_ = duration;
        demoDuration_ = duration;
        idleTimer_ = 0.0f;
    }

    // Keep constant presentation cadence during sleep (avoids Win11 25H2 DWM/MPO
    // surface-fallback blackouts triggered by sudden 60->30 FPS throttling on static layered windows!)
    int recommendedFps(int maxCapFps = 60) const {
        return maxCapFps;
    }

    void update(float dt, const InputState& in, float dpiScale, SpeedMode speedMode = SpeedMode::Turbo,
                BeanId bean = BeanId::Shu) {
        dt = clampf(dt, 0.001f, 0.05f);
        time_ += static_cast<double>(dt);
        // Keep cyclic float time bounded in [0, 86400) so multi-week 120 Hz sessions never lose precision
        const float animT = static_cast<float>(std::fmod(time_, 86400.0));

        float cdx = in.cursorX - lastCurX_;
        float cdy = in.cursorY - lastCurY_;
        float cDist = std::hypot(cdx, cdy);
        float cSpeed = cDist / dt / std::max(dpiScale, 0.5f);
        lastCurX_ = in.cursorX;
        lastCurY_ = in.cursorY;

        // Shake vs gentle petting detection
        if (std::fabs(cdx) > 4.0f * dpiScale) {
            float sign = cdx > 0.0f ? 1.0f : -1.0f;
            if (lastSignX_ != 0.0f && sign != lastSignX_) {
                if (cSpeed > 1500.0f) {
                    shakeEnergy_ += 1.0f;
                } else if (cSpeed > 180.0f && cSpeed < 950.0f &&
                           std::hypot(in.cursorX - posX, in.cursorY - posY) < 130.0f * dpiScale) {
                    petEnergy_ += 0.65f;
                }
            }
            lastSignX_ = sign;
        }
        shakeEnergy_ = std::max(0.0f, shakeEnergy_ - dt * 2.4f);
        petEnergy_   = std::max(0.0f, petEnergy_   - dt * 1.1f);

        // Input event triggers
        if (in.leftClicked || in.rightClicked) {
            wakeIfSleeping();
            clickTimer_ = 0.50f;
            clickDuration_ = 0.50f;
            idleTimer_ = 0.0f;
        }
        if (in.middleClicked) {
            triggerDemo(ClipId::LongStretch, 2.9f);
        }
        if (std::fabs(in.scrollDelta) > 0.01f) {
            wakeIfSleeping();
            scrollTimer_ = 0.46f;
            scrollDuration_ = 0.46f;
            scrollDir_ = (in.scrollDelta > 0.0f) ? 1.0f : -1.0f;
            idleTimer_ = 0.0f;
        }
        if (shakeEnergy_ >= 4.2f && shockTimer_ <= 0.0f) {
            wakeIfSleeping();
            shockTimer_ = 1.45f;
            shockDuration_ = 1.45f;
            shakeEnergy_ = 0.0f;
            idleTimer_ = 0.0f;
        }
        if (petEnergy_ >= 3.2f && happyTimer_ <= 0.0f) {
            wakeIfSleeping();
            happyTimer_ = 2.0f;
            petEnergy_ = 0.0f;
            idleTimer_ = 0.0f;
        }

        // Adaptive cursor low-pass filter for chase steering:
        // filters out 1px integer mouse-staircase quantization at low speed while staying snappy on fast whips!
        float curFilterRate = lerpf(16.0f, 52.0f, smoothstep(45.0f, 320.0f, cSpeed));
        float curAlpha = 1.0f - std::exp(-dt * curFilterRate);
        smoothCurX_ = lerpf(smoothCurX_, in.cursorX, curAlpha);
        smoothCurY_ = lerpf(smoothCurY_, in.cursorY, curAlpha);

        // C1-continuous cursor chasing kinematics:
        // ZERO discontinuity at stopRadius -> slow drags glide smoothly at exact hand speed,
        // while fast far whips build directional Turbo Boost with inertial SkidBrake turnarounds!
        float stopRadius = 56.0f * dpiScale;
        float toX = smoothCurX_ - posX;
        float toY = smoothCurY_ - posY;
        float dist = std::hypot(toX, toY);
        float invDpi = 1.0f / std::max(dpiScale, 0.5f);
        float excess = std::max(0.0f, dist - stopRadius); // 0 right at stopRadius (smooth C1 ramp!)

        // Smooth drag-hold latch: prevents DragPush <-> Idle flicker during ultra-slow 1px/frame dragging!
        if (in.leftDown) {
            if (cDist > 0.5f || excess > 2.0f * dpiScale) {
                dragHoldTimer_ = 0.28f;
            } else {
                dragHoldTimer_ = std::max(0.0f, dragHoldTimer_ - dt);
            }
        } else {
            dragHoldTimer_ = 0.0f;
        }

        bool moving = false;
        bool zooming = false;
        bool skidding = false;
        float skidIntensity = 0.0f;

        if (excess > 0.5f * dpiScale) {
            wakeIfSleeping();
            idleTimer_ = 0.0f;
            float nx = toX / std::max(dist, 1e-4f);
            float ny = toY / std::max(dist, 1e-4f);

            float curSpdPx = std::hypot(velX, velY);
            float curSpd = curSpdPx * invDpi;

            float align = 1.0f;
            if (curSpd > 55.0f) {
                align = (velX * nx + velY * ny) / curSpdPx;
            }

            if (speedMode == SpeedMode::Turbo) {
                // Only build turbo when genuinely chasing across distance (keeps slow drags calm & smooth!)
                if (align > 0.72f && excess > 65.0f * dpiScale) {
                    float buildRate = (curSpd > 160.0f) ? 1.0f : 0.55f;
                    chaseTime_ = std::min(chaseTime_ + dt * buildRate, 2.2f);
                } else if (align > 0.20f) {
                    chaseTime_ = std::max(0.0f, chaseTime_ - dt * 2.4f);
                } else {
                    chaseTime_ = (align < -0.15f) ? 0.0f : std::max(0.0f, chaseTime_ - dt * 7.5f);
                }

                float turbo01 = smoothstep(0.24f, 1.35f, chaseTime_);
                float turboCap = lerpf(380.0f, 2250.0f, turbo01 * turbo01) * dpiScale;
                // Continuous from 0 at excess==0: locks effortlessly to any slow drag speed (e.g. 30-120 px/s)!
                float gentleGain = lerpf(5.0f, 7.8f, turbo01);
                float maxBrakeSpeed = std::sqrt(2.0f * (3400.0f * dpiScale) * excess);
                float desiredSpeed = std::min(turboCap, std::min(maxBrakeSpeed, excess * gentleGain));

                if (curSpd > 210.0f && align < 0.20f) {
                    skidding = true;
                    skidIntensity = clampf((curSpd - 180.0f) / 700.0f, 0.3f, 1.0f);
                    float brakeDecel = (3400.0f + curSpd * 1.4f) * dpiScale;
                    float dv = brakeDecel * dt;
                    if (curSpdPx > dv) {
                        float keep = (curSpdPx - dv) / curSpdPx;
                        velX *= keep;
                        velY *= keep;
                    } else {
                        velX = 0.0f;
                        velY = 0.0f;
                    }
                    float steer = 950.0f * dpiScale * dt;
                    velX += nx * steer;
                    velY += ny * steer;
                } else {
                    float tvx = nx * desiredSpeed;
                    float tvy = ny * desiredSpeed;
                    // Smooth exponential velocity tracking eliminates 1px step-snap jitter at low speeds!
                    float velRate = lerpf(11.0f, 22.0f, turbo01);
                    float velAlpha = 1.0f - std::exp(-dt * velRate);
                    float dvx = (tvx - velX) * velAlpha;
                    float dvy = (tvy - velY) * velAlpha;
                    float dvLen = std::hypot(dvx, dvy);
                    bool slowing = (desiredSpeed < curSpdPx);
                    float maxAccel = slowing
                        ? (3600.0f + curSpd * 1.2f) * dpiScale
                        : lerpf(1350.0f, 3400.0f, turbo01) * dpiScale;
                    float maxStep = maxAccel * dt;
                    if (dvLen > maxStep && dvLen > 1e-4f) {
                        float k = maxStep / dvLen;
                        velX += dvx * k;
                        velY += dvy * k;
                    } else {
                        velX += dvx;
                        velY += dvy;
                    }
                }
            } else {
                chaseTime_ = 0.0f;
                // Continuous far/near speed cap (360 near cursor -> 740 far) over a smooth
                // band instead of a hard 740<->360 step at excess==220, which caused a
                // speed limit cycle and rapid Run/Walk chatter around the zoom threshold.
                float farT = smoothstep(120.0f * dpiScale, 320.0f * dpiScale, excess);
                float maxSpeed = lerpf(360.0f, 740.0f, farT) * dpiScale;
                float desiredSpeed = std::min(maxSpeed, excess * 4.8f);
                float tvx = nx * desiredSpeed;
                float tvy = ny * desiredSpeed;
                float velAlpha = 1.0f - std::exp(-dt * 11.5f);
                float dvx = (tvx - velX) * velAlpha;
                float dvy = (tvy - velY) * velAlpha;
                float dvLen = std::hypot(dvx, dvy);
                float maxAccel = (align < 0.2f ? 2400.0f : 1500.0f) * dpiScale;
                float maxStep = maxAccel * dt;
                if (dvLen > maxStep && dvLen > 1e-4f) {
                    velX += dvx * (maxStep / dvLen);
                    velY += dvy * (maxStep / dvLen);
                } else {
                    velX += dvx;
                    velY += dvy;
                }
                if (curSpd > 260.0f && align < 0.05f) {
                    skidding = true;
                    skidIntensity = 0.55f;
                }
            }

            posX += velX * dt;
            posY += velY * dt;

            float spd = std::hypot(velX, velY) * invDpi;
            // Hysteresis prevents rapid Walk <-> Idle toggling during gentle creeping!
            float moveThresh = wasMoving_ ? 10.0f : 22.0f;
            moving = (spd > moveThresh);
            // Run/Walk selection uses hysteresis so threshold ripple can never chatter clips.
            if (skidding) {
                zoomingLatch_ = false;
            } else if (speedMode == SpeedMode::Turbo) {
                bool enter = (spd > 520.0f && chaseTime_ > 0.36f && align > 0.55f);
                bool stay  = zoomingLatch_ && spd > 420.0f && chaseTime_ > 0.20f && align > 0.45f;
                zoomingLatch_ = enter || stay;
            } else {
                bool enter = (spd > 440.0f && align > 0.55f);
                bool stay  = zoomingLatch_ && spd > 340.0f && align > 0.45f;
                zoomingLatch_ = enter || stay;
            }
            zooming = zoomingLatch_;
            if (spd > peakMoveSpeed_) peakMoveSpeed_ = spd;

            // Smooth continuous yaw (blend front-gaze offset seamlessly out as speed rises -> zero boundary snap!)
            if (spd > 8.0f || excess > 2.0f * dpiScale) {
                float idleBias = (1.0f - smoothstep(10.0f, 55.0f, spd)) * (1.0f - smoothstep(0.0f, 16.0f * dpiScale, excess));
                float desiredYaw = (align > 0.68f && spd > 90.0f)
                    ? std::atan2(velX, velY)
                    : std::atan2(toX, toY + 35.0f * dpiScale * idleBias);
                float diff = wrapAngle(desiredYaw - facingYaw);

                if (turnDirLock_ == 0 && std::fabs(diff) > 2.35f) {
                    turnDirLock_ = (facingYaw >= 0.0f) ? -1 : 1;
                }
                if (turnDirLock_ != 0) {
                    if (diff * static_cast<float>(turnDirLock_) < 0.0f) {
                        diff += static_cast<float>(turnDirLock_) * TAU;
                    }
                    if (std::fabs(diff) < 0.45f) {
                        turnDirLock_ = 0;
                    }
                }

                float turnRate = skidding ? 8.5f : lerpf(4.5f, 11.5f, smoothstep(15.0f, 140.0f, spd));
                float step = diff * (1.0f - std::exp(-dt * turnRate));
                facingYaw = wrapAngle(facingYaw + step);
            }
        } else {
            chaseTime_ = std::max(0.0f, chaseTime_ - dt * 5.0f);
            zoomingLatch_ = false;
            // Smooth inertial stop damping when arriving at cursor
            float damp = std::exp(-dt * 12.0f);
            velX *= damp;
            velY *= damp;
            posX += velX * dt;
            posY += velY * dt;

            float spd = std::hypot(velX, velY) * invDpi;
            moving = (spd > (wasMoving_ ? 10.0f : 22.0f));

            // Only trigger BrakeSettle rebound when stopping from a genuine brisk run (> 300 px/s), never slow drags!
            if (wasMoving_ && !moving && peakMoveSpeed_ > 300.0f) {
                brakeTimer_ = 0.38f;
                brakeDuration_ = 0.38f;
                brakeStrength_ = clampf(peakMoveSpeed_ / 520.0f, 0.45f, 1.25f);
                peakMoveSpeed_ = 0.0f;
            } else if (!moving) {
                peakMoveSpeed_ = 0.0f;
            }

            if (cDist > 3.0f * dpiScale || in.leftDown) {
                if (sleepStage_ != SleepStage::Awake) wakeIfSleeping();
                idleTimer_ = 0.0f;
            } else if (demoTimer_ <= 0.0f && wakeTimer_ <= 0.0f) {
                idleTimer_ += dt;
            }

            if (sleepStage_ == SleepStage::Awake && dist > 14.0f * dpiScale && demoTimer_ <= 0.0f) {
                turnDirLock_ = 0;
                float lookYaw = std::atan2(toX, toY + 35.0f * dpiScale);
                facingYaw = lerpAngle(facingYaw, lookYaw, 1.0f - std::exp(-dt * 4.0f));
            }

            // Multi-stage natural sleep progression: Awake (0..6.5s) -> Drowsy (2.4s) -> LieDown (1.15s) -> Sleeping!
            if (sleepStage_ == SleepStage::Awake && idleTimer_ > 6.5f) {
                sleepStage_ = SleepStage::Drowsy;
                stageTimer_ = 0.0f;
            } else if (sleepStage_ == SleepStage::Drowsy) {
                stageTimer_ += dt;
                if (stageTimer_ >= 2.4f) {
                    sleepStage_ = SleepStage::LyingDown;
                    stageTimer_ = 0.0f;
                }
            } else if (sleepStage_ == SleepStage::LyingDown) {
                stageTimer_ += dt;
                if (stageTimer_ >= 1.15f) {
                    sleepStage_ = SleepStage::Sleeping;
                    stageTimer_ = 0.0f;
                }
            }
        }
        wasMoving_ = moving;

        // Smooth natural blinking (sinusoidal close-open curve, never hard instant pop!)
        blinkCooldown_ -= dt;
        if (blinkCooldown_ <= 0.0f) {
            blinkTimer_ = 0.18f;
            blinkCooldown_ = 2.8f + std::fmod(animT * 1.73f, 2.8f);
        }
        float blinkOpen = 1.0f;
        if (blinkTimer_ > 0.0f) {
            blinkTimer_ = std::max(0.0f, blinkTimer_ - dt);
            float bu = 1.0f - (blinkTimer_ / 0.18f);
            blinkOpen = 1.0f - std::sin(bu * PI);
        }

        // Integrate walk gait phase (frame-rate & uptime independent). Computing phase as
        // time_ * walkFreq(spd) amplifies any speed change by time_, causing gait jitter.
        float walkSpd = std::hypot(velX, velY) * invDpi;
        float walkSpd01 = clampf(walkSpd / 380.0f, 0.0f, 1.0f);
        walkPhase_ += dt * clips::walkFreq(walkSpd01);
        if (walkPhase_ >= TAU) walkPhase_ -= TAU;

        // Tick timers
        if (demoTimer_   > 0.0f) demoTimer_   = std::max(0.0f, demoTimer_   - dt);
        if (shockTimer_  > 0.0f) shockTimer_  = std::max(0.0f, shockTimer_  - dt);
        if (clickTimer_  > 0.0f) clickTimer_  = std::max(0.0f, clickTimer_  - dt);
        if (scrollTimer_ > 0.0f) scrollTimer_ = std::max(0.0f, scrollTimer_ - dt);
        if (happyTimer_  > 0.0f) happyTimer_  = std::max(0.0f, happyTimer_  - dt);
        if (wakeTimer_   > 0.0f) wakeTimer_   = std::max(0.0f, wakeTimer_   - dt);
        if (brakeTimer_  > 0.0f) brakeTimer_  = std::max(0.0f, brakeTimer_  - dt);

        // Evaluate target pose & context-aware transition rate!
        ShuPose target = ShuPose::rest();
        float blendRate = 9.0f; // Organic smooth default

        if (demoTimer_ > 0.0f) {
            activeClip = demoClip_;
            float u = 1.0f - (demoTimer_ / std::max(demoDuration_, 0.01f));
            blendRate = 10.0f;
            switch (demoClip_) {
                case ClipId::HappyHop:    target = clips::evalHappyHop(animT, bean); break;
                case ClipId::LongStretch: target = clips::evalLongStretch(u, animT, bean); blendRate = 8.5f; break;
                case ClipId::Shock:       target = clips::evalShock(u, animT, bean); blendRate = 18.0f; break;
                case ClipId::Nod:         target = clips::evalNod(u, animT, bean); break;
                case ClipId::Run:         target = clips::evalRun(animT, bean); break;
                default:                  target = clips::evalClickBounce(u, animT, bean); break;
            }
        } else if (shockTimer_ > 0.0f) {
            activeClip = ClipId::Shock;
            blendRate = 20.0f;
            target = clips::evalShock(1.0f - shockTimer_ / shockDuration_, animT, bean);
        } else if (clickTimer_ > 0.0f) {
            activeClip = ClipId::ClickBounce;
            blendRate = 18.0f;
            target = clips::evalClickBounce(1.0f - clickTimer_ / clickDuration_, animT, bean);
        } else if (scrollTimer_ > 0.0f) {
            activeClip = ClipId::ScrollRoll;
            blendRate = 16.0f;
            target = clips::evalScrollRoll(1.0f - scrollTimer_ / scrollDuration_, scrollDir_, animT);
        } else if (in.leftDown && dragHoldTimer_ > 0.0f) {
            activeClip = ClipId::DragPush;
            blendRate = 12.0f;
            target = clips::evalDragPush(animT);
        } else if (happyTimer_ > 0.0f) {
            activeClip = ClipId::HappyHop;
            blendRate = 11.0f;
            target = clips::evalHappyHop(animT, bean);
        } else if (wakeTimer_ > 0.0f && !moving) {
            activeClip = ClipId::WakeUp;
            blendRate = 10.0f;
            target = clips::evalWakeUp(1.0f - wakeTimer_ / wakeDuration_, animT, bean);
        } else if (skidding) {
            activeClip = ClipId::SkidBrake;
            blendRate = 16.0f;
            target = clips::evalSkidBrake(skidIntensity, animT);
        } else if (zooming) {
            activeClip = ClipId::Run;
            blendRate = 12.0f;
            target = clips::evalRun(animT, bean);
        } else if (moving) {
            activeClip = ClipId::Walk;
            blendRate = 10.5f;
            float gaitAmp = smoothstep(8.0f, 95.0f, walkSpd);
            target = clips::evalWalkPhase(walkPhase_, animT, walkSpd01, gaitAmp, bean);
        } else if (brakeTimer_ > 0.0f) {
            activeClip = ClipId::BrakeSettle;
            blendRate = 14.0f;
            target = clips::evalBrakeSettle(1.0f - brakeTimer_ / brakeDuration_, brakeStrength_, animT);
        } else if (sleepStage_ == SleepStage::Drowsy) {
            activeClip = ClipId::Drowsy;
            blendRate = 6.5f;
            target = clips::evalDrowsy(clampf(stageTimer_ / 2.4f, 0.0f, 1.0f), animT);
        } else if (sleepStage_ == SleepStage::LyingDown) {
            activeClip = ClipId::LieDown;
            blendRate = 7.0f;
            target = clips::evalLieDown(clampf(stageTimer_ / 1.15f, 0.0f, 1.0f), animT);
        } else if (sleepStage_ == SleepStage::Sleeping) {
            activeClip = ClipId::Sleep;
            blendRate = 6.0f;
            target = clips::evalSleep(animT, bean);
        } else {
            activeClip = ClipId::Idle;
            blendRate = 7.5f;
            target = clips::evalIdle(animT, blinkOpen, bean);
        }

        target.yaw = facingYaw;
        float blend = 1.0f - std::exp(-dt * blendRate);
        currentPose = ShuPose::lerp(currentPose, target, blend);
        currentPose.expr = target.expr;
        // Fade Zzz quickly when awake so it never lingers over awake expressions!
        if (target.fxZzz < 0.01f && currentPose.fxZzz > 0.0f) {
            currentPose.fxZzz = std::max(0.0f, currentPose.fxZzz - dt * 5.0f);
        }
    }

private:
    enum class SleepStage { Awake, Drowsy, LyingDown, Sleeping };

    void wakeIfSleeping() {
        if (sleepStage_ == SleepStage::Sleeping || sleepStage_ == SleepStage::LyingDown) {
            wakeTimer_ = 0.68f;
            wakeDuration_ = 0.68f;
        }
        sleepStage_ = SleepStage::Awake;
        stageTimer_ = 0.0f;
    }

    double time_ = 0.0;
    float walkPhase_ = 0.0f;
    bool  zoomingLatch_ = false;
    float lastCurX_ = 0.0f, lastCurY_ = 0.0f;
    float smoothCurX_ = 0.0f, smoothCurY_ = 0.0f;
    float lastSignX_ = 0.0f;
    float shakeEnergy_ = 0.0f;
    float petEnergy_ = 0.0f;
    float idleTimer_ = 0.0f;
    float chaseTime_ = 0.0f;
    float dragHoldTimer_ = 0.0f;
    int   turnDirLock_ = 0; // -1 or +1 to prevent ±PI branch-cut flip-flop during 180° U-turns

    SleepStage sleepStage_ = SleepStage::Awake;
    float stageTimer_ = 0.0f;
    bool  wasMoving_ = false;
    float peakMoveSpeed_ = 0.0f;

    float blinkCooldown_ = 2.6f;
    float blinkTimer_ = 0.0f;

    float clickTimer_ = 0.0f, clickDuration_ = 0.50f;
    float scrollTimer_ = 0.0f, scrollDuration_ = 0.46f;
    float scrollDir_ = 1.0f;
    float shockTimer_ = 0.0f, shockDuration_ = 1.45f;
    float happyTimer_ = 0.0f;
    float wakeTimer_  = 0.0f, wakeDuration_  = 0.68f;
    float brakeTimer_ = 0.0f, brakeDuration_ = 0.38f;
    float brakeStrength_ = 0.6f;

    ClipId demoClip_ = ClipId::Idle;
    float demoTimer_ = 0.0f, demoDuration_ = 1.0f;
};

} // namespace shu
