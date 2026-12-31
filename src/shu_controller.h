#pragma once

#include "shu_clips.h"
#include <algorithm>
#include <cmath>
#include <cstdint>

namespace shu {

enum class SpeedMode : int {
    Normal = 0, // Classic gentle chase speed
    Turbo  = 1, // Time-based turbo boost acceleration across screen
};

enum class BehaviorMode : int {
    Follow     = 0, // Follow cursor with configurable separation distance (default)
    FreeRoam   = 1, // Autonomous desktop strolling & napping, staying away from cursor
    Stationary = 2, // Stand in place at a chosen desktop spot (proximity interaction still active)
};

struct WorkBounds {
    float minX  = 80.0f;
    float minY  = 110.0f;
    float maxX  = 1840.0f;
    float maxY  = 980.0f;
    bool  valid = false;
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
        closeTimer_ = 0.0f;
        dragHoldTimer_ = 0.0f;
        turnDirLock_ = 0;
        walkPhase_ = 0.0f;
        zoomingLatch_ = false;
        wasMoving_ = false;
        peakMoveSpeed_ = 0.0f;
        sleepStage_ = SleepStage::Awake;
        stageTimer_ = 0.0f;
        roamState_ = RoamState::Pause;
        roamTimer_ = 0.5f;
        roamStrollCount_ = 0;
        roamLookYaw_ = facingYaw;
        currentPose = ShuPose::rest();
        currentPose.yaw = facingYaw;
    }

    void setPosition(float x, float y) {
        posX = x;
        posY = y;
        velX = velY = 0.0f;
        chaseTime_ = 0.0f;
        closeTimer_ = 0.0f;
        dragHoldTimer_ = 0.0f;
        zoomingLatch_ = false;
        wasMoving_ = false;
        peakMoveSpeed_ = 0.0f;
        turnDirLock_ = 0;
    }

    void onBehaviorModeChanged(BehaviorMode nextMode, const WorkBounds& bounds) {
        chaseTime_ = 0.0f;
        closeTimer_ = 0.0f;
        dragHoldTimer_ = 0.0f;
        zoomingLatch_ = false;
        turnDirLock_ = 0;
        if (bounds.valid && nextMode != BehaviorMode::Follow) {
            posX = clampf(posX, bounds.minX, bounds.maxX);
            posY = clampf(posY, bounds.minY, bounds.maxY);
        }
        if (nextMode == BehaviorMode::FreeRoam) {
            velX = velY = 0.0f;
            wasMoving_ = false;
            peakMoveSpeed_ = 0.0f;
            wakeIfSleeping();
            idleTimer_ = 0.0f;
            roamState_ = RoamState::Pause;
            roamTimer_ = 0.35f; // Start strolling right away so mode switch feels alive!
            roamReplanCooldown_ = 0.0f;
            roamStrollCount_ = 0;
            roamLookYaw_ = facingYaw;
        } else if (nextMode == BehaviorMode::Stationary) {
            velX = velY = 0.0f;
            wasMoving_ = false;
            peakMoveSpeed_ = 0.0f;
            wakeIfSleeping();
            idleTimer_ = 0.0f;
            // Face gently toward viewer if previously facing straight away
            if (std::fabs(facingYaw) > 1.75f) {
                facingYaw = (facingYaw >= 0.0f) ? 0.35f : -0.35f;
            }
        }
    }

    void triggerDemo(ClipId clip, float duration = 2.6f) {
        if (clip == ClipId::Sleep) {
            // Trigger full natural Drowsy -> LieDown -> Sleep sequence!
            demoTimer_ = 0.0f;
            idleTimer_ = 6.8f;
            sleepStage_ = SleepStage::Drowsy;
            stageTimer_ = 0.0f;
            roamState_ = RoamState::Pause;
            roamTimer_ = std::max(roamTimer_, 14.0f);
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
                BeanId bean = BeanId::Shu, BehaviorMode behavior = BehaviorMode::Follow,
                float followDistLogical = 56.0f, const WorkBounds& bounds = WorkBounds{}) {
        dt = clampf(dt, 0.001f, 0.05f);
        time_ += static_cast<double>(dt);
        // Keep cyclic float time bounded in [0, 86400) so multi-week 120 Hz sessions never lose precision
        const float animT = static_cast<float>(std::fmod(time_, 86400.0));
        const float safeDpi = std::max(dpiScale, 0.5f);
        const float invDpi = 1.0f / safeDpi;

        float cdx = in.cursorX - lastCurX_;
        float cdy = in.cursorY - lastCurY_;
        float cDist = std::hypot(cdx, cdy);
        float cSpeed = cDist / dt * invDpi;
        lastCurX_ = in.cursorX;
        lastCurY_ = in.cursorY;

        const float distToRawCur = std::hypot(in.cursorX - posX, in.cursorY - posY);
        const bool isFollow = (behavior == BehaviorMode::Follow);
        const bool nearPet = (distToRawCur < 115.0f * safeDpi);

        // Shake vs gentle petting detection
        if (std::fabs(cdx) > 4.0f * safeDpi) {
            float sign = cdx > 0.0f ? 1.0f : -1.0f;
            if (lastSignX_ != 0.0f && sign != lastSignX_) {
                if (cSpeed > 1500.0f && (isFollow || distToRawCur < 150.0f * safeDpi)) {
                    shakeEnergy_ += 1.0f;
                } else if (cSpeed > 180.0f && cSpeed < 950.0f &&
                           distToRawCur < 130.0f * safeDpi) {
                    petEnergy_ += 0.65f;
                }
            }
            lastSignX_ = sign;
        }
        shakeEnergy_ = std::max(0.0f, shakeEnergy_ - dt * 2.4f);
        petEnergy_   = std::max(0.0f, petEnergy_   - dt * 1.1f);

        // Input event triggers: global in Follow mode, proximity-only in FreeRoam / Stationary so
        // normal desktop work elsewhere on screen never disturbs a roaming or napping bean!
        const bool allowClickReact = isFollow || nearPet;
        if (allowClickReact && (in.leftClicked || in.rightClicked)) {
            wakeIfSleeping();
            clickTimer_ = 0.50f;
            clickDuration_ = 0.50f;
            idleTimer_ = 0.0f;
        }
        if (allowClickReact && in.middleClicked) {
            triggerDemo(ClipId::LongStretch, 2.9f);
        }
        if (allowClickReact && std::fabs(in.scrollDelta) > 0.01f) {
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

        bool moving = false;
        bool zooming = false;
        bool skidding = false;
        float skidIntensity = 0.0f;

        auto steerFacingToward = [&](float desiredYaw, float rate) {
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
            float step = diff * (1.0f - std::exp(-dt * rate));
            facingYaw = wrapAngle(facingYaw + step);
        };

        auto advanceSleepStages = [&]() {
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
        };

        const float clampedFollowDist = clampf(followDistLogical, 30.0f, 400.0f);

        if (behavior == BehaviorMode::Follow) {
            // C1-continuous cursor chasing kinematics with configurable distance & optional keep-out sidestep!
            float stopRadius = clampedFollowDist * safeDpi;
            float keepOutRadius = (clampedFollowDist >= 90.0f)
                ? std::max(0.0f, (clampedFollowDist - 40.0f) * safeDpi)
                : 0.0f;
            float toX = smoothCurX_ - posX;
            float toY = smoothCurY_ - posY;
            float dist = std::hypot(toX, toY);
            float excess = std::max(0.0f, dist - stopRadius);

            // Smooth drag-hold latch: prevents DragPush <-> Idle flicker during ultra-slow 1px/frame dragging!
            if (in.leftDown) {
                if (cDist > 0.5f || excess > 2.0f * safeDpi) {
                    dragHoldTimer_ = 0.28f;
                } else {
                    dragHoldTimer_ = std::max(0.0f, dragHoldTimer_ - dt);
                }
            } else {
                dragHoldTimer_ = 0.0f;
            }

            if (excess > 0.5f * safeDpi) {
                closeTimer_ = 0.0f;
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
                    if (align > 0.72f && excess > 65.0f * safeDpi) {
                        float buildRate = (curSpd > 160.0f) ? 1.0f : 0.55f;
                        chaseTime_ = std::min(chaseTime_ + dt * buildRate, 2.2f);
                    } else if (align > 0.20f) {
                        chaseTime_ = std::max(0.0f, chaseTime_ - dt * 2.4f);
                    } else {
                        chaseTime_ = (align < -0.15f) ? 0.0f : std::max(0.0f, chaseTime_ - dt * 7.5f);
                    }

                    float turbo01 = smoothstep(0.24f, 1.35f, chaseTime_);
                    float turboCap = lerpf(380.0f, 2250.0f, turbo01 * turbo01) * safeDpi;
                    float gentleGain = lerpf(5.0f, 7.8f, turbo01);
                    float maxBrakeSpeed = std::sqrt(2.0f * (3400.0f * safeDpi) * excess);
                    float desiredSpeed = std::min(turboCap, std::min(maxBrakeSpeed, excess * gentleGain));

                    if (curSpd > 210.0f && align < 0.20f) {
                        skidding = true;
                        skidIntensity = clampf((curSpd - 180.0f) / 700.0f, 0.3f, 1.0f);
                        float brakeDecel = (3400.0f + curSpd * 1.4f) * safeDpi;
                        float dv = brakeDecel * dt;
                        if (curSpdPx > dv) {
                            float keep = (curSpdPx - dv) / curSpdPx;
                            velX *= keep;
                            velY *= keep;
                        } else {
                            velX = 0.0f;
                            velY = 0.0f;
                        }
                        float steer = 950.0f * safeDpi * dt;
                        velX += nx * steer;
                        velY += ny * steer;
                    } else {
                        float tvx = nx * desiredSpeed;
                        float tvy = ny * desiredSpeed;
                        float velRate = lerpf(11.0f, 22.0f, turbo01);
                        float velAlpha = 1.0f - std::exp(-dt * velRate);
                        float dvx = (tvx - velX) * velAlpha;
                        float dvy = (tvy - velY) * velAlpha;
                        float dvLen = std::hypot(dvx, dvy);
                        bool slowing = (desiredSpeed < curSpdPx);
                        float maxAccel = slowing
                            ? (3600.0f + curSpd * 1.2f) * safeDpi
                            : lerpf(1350.0f, 3400.0f, turbo01) * safeDpi;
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
                    float farT = smoothstep(120.0f * safeDpi, 320.0f * safeDpi, excess);
                    float maxSpeed = lerpf(360.0f, 740.0f, farT) * safeDpi;
                    float desiredSpeed = std::min(maxSpeed, excess * 4.8f);
                    float tvx = nx * desiredSpeed;
                    float tvy = ny * desiredSpeed;
                    float velAlpha = 1.0f - std::exp(-dt * 11.5f);
                    float dvx = (tvx - velX) * velAlpha;
                    float dvy = (tvy - velY) * velAlpha;
                    float dvLen = std::hypot(dvx, dvy);
                    float maxAccel = (align < 0.2f ? 2400.0f : 1500.0f) * safeDpi;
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
                float moveThresh = wasMoving_ ? 10.0f : 22.0f;
                moving = (spd > moveThresh);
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

                if (spd > 8.0f || excess > 2.0f * safeDpi) {
                    float idleBias = (1.0f - smoothstep(10.0f, 55.0f, spd)) *
                                     (1.0f - smoothstep(0.0f, 16.0f * safeDpi, excess));
                    float desiredYaw = (align > 0.68f && spd > 90.0f)
                        ? std::atan2(velX, velY)
                        : std::atan2(toX, toY + 35.0f * safeDpi * idleBias);
                    float turnRate = skidding ? 8.5f : lerpf(4.5f, 11.5f, smoothstep(15.0f, 140.0f, spd));
                    steerFacingToward(desiredYaw, turnRate);
                }
            } else {
                // Inside follow radius: check optional keep-out sidestep for large follow distances (>=90px)
                chaseTime_ = std::max(0.0f, chaseTime_ - dt * 5.0f);
                zoomingLatch_ = false;

                bool steppingAside = false;
                if (keepOutRadius > 0.0f && dist < keepOutRadius && petEnergy_ < 1.0f) {
                    closeTimer_ += dt;
                    if (closeTimer_ >= 0.14f) {
                        float desiredSep = (clampedFollowDist - 12.0f) * safeDpi; // Strictly inside stopRadius -> zero oscillation!
                        float tx = posX, ty = posY;
                        pickStepAsideTarget(smoothCurX_, smoothCurY_, desiredSep, bounds, tx, ty);
                        float ex = tx - posX;
                        float ey = ty - posY;
                        float eDist = std::hypot(ex, ey);
                        float candSep = std::hypot(tx - smoothCurX_, ty - smoothCurY_);
                        if (eDist > 4.0f * safeDpi && candSep > dist + 8.0f * safeDpi) {
                            steppingAside = true;
                            wakeIfSleeping();
                            idleTimer_ = 0.0f;
                            float nx = ex / eDist;
                            float ny = ey / eDist;
                            float desiredSpd = std::min(300.0f * safeDpi, eDist * 4.5f);
                            float velAlpha = 1.0f - std::exp(-dt * 10.0f);
                            velX = lerpf(velX, nx * desiredSpd, velAlpha);
                            velY = lerpf(velY, ny * desiredSpd, velAlpha);
                            posX += velX * dt;
                            posY += velY * dt;
                            clampPosAndOutwardVel(bounds);
                            float spd = std::hypot(velX, velY) * invDpi;
                            moving = (spd > (wasMoving_ ? 10.0f : 22.0f));
                            if (spd > 12.0f) {
                                steerFacingToward(std::atan2(velX, velY), 7.5f);
                            }
                        }
                    }
                } else {
                    closeTimer_ = std::max(0.0f, closeTimer_ - dt * 3.0f);
                }

                if (!steppingAside) {
                    float damp = std::exp(-dt * 12.0f);
                    velX *= damp;
                    velY *= damp;
                    posX += velX * dt;
                    posY += velY * dt;
                    // Keep settled Follow position visible when cursor is on the same monitor (never blocks monitor crossings!)
                    if (bounds.valid &&
                        in.cursorX >= bounds.minX - 160.0f * safeDpi && in.cursorX <= bounds.maxX + 160.0f * safeDpi &&
                        in.cursorY >= bounds.minY - 160.0f * safeDpi && in.cursorY <= bounds.maxY + 160.0f * safeDpi) {
                        clampPosAndOutwardVel(bounds);
                    }

                    float spd = std::hypot(velX, velY) * invDpi;
                    moving = (spd > (wasMoving_ ? 10.0f : 22.0f));

                    if (wasMoving_ && !moving && peakMoveSpeed_ > 300.0f) {
                        brakeTimer_ = 0.38f;
                        brakeDuration_ = 0.38f;
                        brakeStrength_ = clampf(peakMoveSpeed_ / 520.0f, 0.45f, 1.25f);
                        peakMoveSpeed_ = 0.0f;
                    } else if (!moving) {
                        peakMoveSpeed_ = 0.0f;
                    }

                    if (cDist > 3.0f * safeDpi || in.leftDown) {
                        if (sleepStage_ != SleepStage::Awake) wakeIfSleeping();
                        idleTimer_ = 0.0f;
                    } else if (demoTimer_ <= 0.0f && wakeTimer_ <= 0.0f) {
                        idleTimer_ += dt;
                    }

                    if (sleepStage_ == SleepStage::Awake && dist > 14.0f * safeDpi && demoTimer_ <= 0.0f) {
                        turnDirLock_ = 0;
                        float lookYaw = std::atan2(toX, toY + 35.0f * safeDpi);
                        facingYaw = lerpAngle(facingYaw, lookYaw, 1.0f - std::exp(-dt * 4.0f));
                    }

                    advanceSleepStages();
                }
            }
        } else if (behavior == BehaviorMode::FreeRoam) {
            chaseTime_ = 0.0f;
            closeTimer_ = 0.0f;
            dragHoldTimer_ = 0.0f;
            zoomingLatch_ = false;
            peakMoveSpeed_ = 0.0f;

            if (bounds.valid) {
                posX = clampf(posX, bounds.minX, bounds.maxX);
                posY = clampf(posY, bounds.minY, bounds.maxY);
            }

            const bool busyAnim = (demoTimer_ > 0.0f || shockTimer_ > 0.0f || clickTimer_ > 0.0f ||
                                   scrollTimer_ > 0.0f || happyTimer_ > 0.0f || wakeTimer_ > 0.0f);
            if (roamReplanCooldown_ > 0.0f) roamReplanCooldown_ = std::max(0.0f, roamReplanCooldown_ - dt);
            if (busyAnim) {
                float damp = std::exp(-dt * 12.0f);
                velX *= damp;
                velY *= damp;
                posX += velX * dt;
                posY += velY * dt;
                clampPosAndOutwardVel(bounds);
            } else if (roamState_ == RoamState::Walk) {
                wakeIfSleeping();
                idleTimer_ = 0.0f;
                if (bounds.valid) {
                    roamTargetX_ = clampf(roamTargetX_, bounds.minX, bounds.maxX);
                    roamTargetY_ = clampf(roamTargetY_, bounds.minY, bounds.maxY);
                }
                float dx = roamTargetX_ - posX;
                float dy = roamTargetY_ - posY;
                float rem = std::hypot(dx, dy);
                roamTimer_ -= dt;

                // Replan gracefully if the user moved the cursor right across the current walk segment!
                float avoidR = std::max(130.0f, clampedFollowDist * 0.75f) * safeDpi;
                if (roamReplanCooldown_ <= 0.0f && rem > 40.0f * safeDpi &&
                    distPointToSeg(in.cursorX, in.cursorY, posX, posY, roamTargetX_, roamTargetY_) < avoidR) {
                    float dotAhead = (in.cursorX - posX) * dx + (in.cursorY - posY) * dy;
                    if (dotAhead > 0.0f) {
                        pickRoamWaypoint(bounds, in.cursorX, in.cursorY, clampedFollowDist, safeDpi);
                        roamReplanCooldown_ = 0.85f;
                        dx = roamTargetX_ - posX;
                        dy = roamTargetY_ - posY;
                        rem = std::hypot(dx, dy);
                    }
                }

                if (rem < 14.0f * safeDpi || roamTimer_ <= 0.0f) {
                    roamState_ = RoamState::Pause;
                    ++roamStrollCount_;
                    bool napRoll = (roamStrollCount_ >= 3 && nextRand01() < 0.45f);
                    if (napRoll) {
                        roamStrollCount_ = 0;
                        roamTimer_ = lerpf(18.0f, 28.0f, nextRand01());
                    } else {
                        roamTimer_ = lerpf(2.8f, 6.2f, nextRand01());
                    }
                    // Gentle curious resting angle (prefers facing somewhat toward the user)
                    roamLookYaw_ = lerpf(-0.95f, 0.95f, nextRand01());
                } else {
                    float nx = dx / rem;
                    float ny = dy / rem;
                    float desiredSpd = std::min(roamSpeed_ * safeDpi, rem * 3.8f);
                    float velAlpha = 1.0f - std::exp(-dt * 8.5f);
                    velX = lerpf(velX, nx * desiredSpd, velAlpha);
                    velY = lerpf(velY, ny * desiredSpd, velAlpha);
                    posX += velX * dt;
                    posY += velY * dt;
                    clampPosAndOutwardVel(bounds);
                    float spd = std::hypot(velX, velY) * invDpi;
                    moving = (spd > (wasMoving_ ? 10.0f : 22.0f));
                    if (spd > 10.0f) {
                        steerFacingToward(std::atan2(velX, velY), 6.5f);
                    }
                }
            } else {
                // RoamState::Pause — stand calmly, blink, look around, or take a nap!
                float damp = std::exp(-dt * 12.0f);
                velX *= damp;
                velY *= damp;
                if (std::hypot(velX, velY) < 1.0f) { velX = velY = 0.0f; }
                posX += velX * dt;
                posY += velY * dt;
                clampPosAndOutwardVel(bounds);

                roamTimer_ -= dt;
                idleTimer_ += dt;
                advanceSleepStages();

                if (sleepStage_ == SleepStage::Awake) {
                    if (distToRawCur < 150.0f * safeDpi && cDist > 2.0f * safeDpi) {
                        float lookYaw = std::atan2(in.cursorX - posX, (in.cursorY - posY) + 35.0f * safeDpi);
                        facingYaw = lerpAngle(facingYaw, lookYaw, 1.0f - std::exp(-dt * 3.5f));
                    } else {
                        facingYaw = lerpAngle(facingYaw, roamLookYaw_, 1.0f - std::exp(-dt * 2.2f));
                    }
                }

                if (roamTimer_ <= 0.0f) {
                    if (sleepStage_ != SleepStage::Awake) {
                        wakeIfSleeping();
                    }
                    idleTimer_ = 0.0f;
                    pickRoamWaypoint(bounds, in.cursorX, in.cursorY, clampedFollowDist, safeDpi);
                    roamState_ = RoamState::Walk;
                }
            }
        } else {
            // BehaviorMode::Stationary — stay firmly put at current coordinates; zero chasing/wandering!
            chaseTime_ = 0.0f;
            closeTimer_ = 0.0f;
            dragHoldTimer_ = 0.0f;
            zoomingLatch_ = false;
            peakMoveSpeed_ = 0.0f;

            float damp = std::exp(-dt * 14.0f);
            velX *= damp;
            velY *= damp;
            if (std::hypot(velX, velY) < 1.0f) { velX = velY = 0.0f; }

            if (bounds.valid) {
                posX = clampf(posX, bounds.minX, bounds.maxX);
                posY = clampf(posY, bounds.minY, bounds.maxY);
            }

            if (demoTimer_ <= 0.0f && wakeTimer_ <= 0.0f) {
                idleTimer_ += dt;
            }
            if (sleepStage_ == SleepStage::Awake && distToRawCur < 150.0f * safeDpi &&
                cDist > 2.5f * safeDpi && demoTimer_ <= 0.0f) {
                float lookYaw = std::atan2(in.cursorX - posX, (in.cursorY - posY) + 35.0f * safeDpi);
                facingYaw = lerpAngle(facingYaw, lookYaw, 1.0f - std::exp(-dt * 3.2f));
            }
            advanceSleepStages();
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

        // Integrate walk gait phase (frame-rate & uptime independent)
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
        } else if (isFollow && in.leftDown && dragHoldTimer_ > 0.0f) {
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
    enum class RoamState  { Pause, Walk };

    void wakeIfSleeping() {
        if (sleepStage_ == SleepStage::Sleeping || sleepStage_ == SleepStage::LyingDown) {
            wakeTimer_ = 0.68f;
            wakeDuration_ = 0.68f;
        }
        sleepStage_ = SleepStage::Awake;
        stageTimer_ = 0.0f;
    }

    float nextRand01() {
        rngState_ = rngState_ * 1664525u + 1013904223u;
        return static_cast<float>((rngState_ >> 8) & 0x00FFFFFFu) * (1.0f / 16777216.0f);
    }

    void clampPosAndOutwardVel(const WorkBounds& bounds) {
        if (!bounds.valid) return;
        if (posX < bounds.minX) { posX = bounds.minX; if (velX < 0.0f) velX = 0.0f; }
        else if (posX > bounds.maxX) { posX = bounds.maxX; if (velX > 0.0f) velX = 0.0f; }
        if (posY < bounds.minY) { posY = bounds.minY; if (velY < 0.0f) velY = 0.0f; }
        else if (posY > bounds.maxY) { posY = bounds.maxY; if (velY > 0.0f) velY = 0.0f; }
    }

    static float distPointToSeg(float px, float py, float ax, float ay, float bx, float by) {
        float vx = bx - ax, vy = by - ay;
        float lenSq = vx * vx + vy * vy;
        if (lenSq < 1e-4f) return std::hypot(px - ax, py - ay);
        float t = clampf(((px - ax) * vx + (py - ay) * vy) / lenSq, 0.0f, 1.0f);
        return std::hypot(px - (ax + t * vx), py - (ay + t * vy));
    }

    void pickStepAsideTarget(float curX, float curY, float desiredSep, const WorkBounds& bounds,
                             float& outX, float& outY) const {
        float ax = posX - curX;
        float ay = posY - curY;
        float len = std::hypot(ax, ay);
        if (len > 1e-3f) {
            ax /= len;
            ay /= len;
        } else {
            ax = std::sin(facingYaw);
            ay = std::cos(facingYaw);
            if (std::hypot(ax, ay) < 1e-3f) { ax = -1.0f; ay = 0.0f; }
        }
        // Full 360-degree escape set so cornered beans can always route cleanly inward/around the cursor!
        static constexpr float ANGLES[8] = {
            0.0f, 0.785398f, -0.785398f, 1.570796f, -1.570796f, 2.356194f, -2.356194f, 3.141593f
        };
        float bestScore = -1e9f;
        outX = posX;
        outY = posY;
        for (float a : ANGLES) {
            float ca = std::cos(a), sa = std::sin(a);
            float dx = ax * ca - ay * sa;
            float dy = ax * sa + ay * ca;
            float cx = curX + dx * desiredSep;
            float cy = curY + dy * desiredSep;
            if (bounds.valid) {
                cx = clampf(cx, bounds.minX, bounds.maxX);
                cy = clampf(cy, bounds.minY, bounds.maxY);
            }
            float dCur = std::hypot(cx - curX, cy - curY);
            float dPos = std::hypot(cx - posX, cy - posY);
            float score = dCur - 0.10f * dPos - 10.0f * std::fabs(a);
            if (score > bestScore) {
                bestScore = score;
                outX = cx;
                outY = cy;
            }
        }
    }

    void pickRoamWaypoint(const WorkBounds& bounds, float curX, float curY,
                          float followDistLogical, float dpiScale) {
        float minX = bounds.valid ? bounds.minX : (posX - 360.0f * dpiScale);
        float maxX = bounds.valid ? bounds.maxX : (posX + 360.0f * dpiScale);
        float minY = bounds.valid ? bounds.minY : (posY - 220.0f * dpiScale);
        float maxY = bounds.valid ? bounds.maxY : (posY + 220.0f * dpiScale);
        if (maxX < minX) { float mid = 0.5f * (minX + maxX); minX = maxX = mid; }
        if (maxY < minY) { float mid = 0.5f * (minY + maxY); minY = maxY = mid; }

        float spanX = std::max(1.0f, maxX - minX);
        float spanY = std::max(1.0f, maxY - minY);
        float avoidCurR = std::max(190.0f, followDistLogical) * dpiScale;

        float bestX = posX, bestY = posY;
        float bestScore = -1e9f;
        for (int attempt = 0; attempt < 8; ++attempt) {
            float angle = nextRand01() * TAU;
            float step = lerpf(170.0f, 520.0f, nextRand01()) * dpiScale;
            float cx = clampf(posX + std::cos(angle) * step, minX, maxX);
            float cy = clampf(posY + std::sin(angle) * step * 0.65f, minY, maxY);
            if (attempt >= 5) {
                cx = lerpf(minX, maxX, nextRand01());
                cy = lerpf(minY, maxY, lerpf(0.25f, 1.0f, nextRand01()));
            }
            float moveDist = std::hypot(cx - posX, cy - posY);
            float curDist = std::hypot(cx - curX, cy - curY);
            float segDist = distPointToSeg(curX, curY, posX, posY, cx, cy);
            float score = std::min(moveDist, 420.0f * dpiScale)
                        + std::min(curDist, avoidCurR * 1.4f) * 1.05f
                        + std::min(segDist, avoidCurR) * 0.85f
                        - ((curDist < avoidCurR) ? (avoidCurR - curDist) * 1.8f : 0.0f)
                        - ((segDist < avoidCurR * 0.75f) ? (avoidCurR * 0.75f - segDist) * 1.5f : 0.0f);
            if (spanX < 80.0f && spanY < 80.0f) score = 0.0f;
            if (score > bestScore) {
                bestScore = score;
                bestX = cx;
                bestY = cy;
            }
        }
        roamTargetX_ = bestX;
        roamTargetY_ = bestY;
        roamSpeed_ = (nextRand01() < 0.20f)
            ? lerpf(225.0f, 265.0f, nextRand01())
            : lerpf(120.0f, 200.0f, nextRand01());
        float dist = std::hypot(roamTargetX_ - posX, roamTargetY_ - posY);
        roamTimer_ = clampf(dist / std::max(roamSpeed_ * dpiScale, 40.0f) + 2.4f, 3.0f, 9.0f);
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
    float closeTimer_ = 0.0f;
    float dragHoldTimer_ = 0.0f;
    int   turnDirLock_ = 0; // -1 or +1 to prevent ±PI branch-cut flip-flop during 180° U-turns

    SleepStage sleepStage_ = SleepStage::Awake;
    float stageTimer_ = 0.0f;
    bool  wasMoving_ = false;
    float peakMoveSpeed_ = 0.0f;

    RoamState roamState_ = RoamState::Pause;
    float roamTargetX_ = 400.0f, roamTargetY_ = 400.0f;
    float roamSpeed_ = 155.0f;
    float roamTimer_ = 1.0f;
    float roamReplanCooldown_ = 0.0f;
    float roamLookYaw_ = 0.35f;
    int   roamStrollCount_ = 0;
    uint32_t rngState_ = 0x5A17C3E9u;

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
