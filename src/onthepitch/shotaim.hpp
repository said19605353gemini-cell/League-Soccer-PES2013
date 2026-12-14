#ifndef _HPP_FOOTBALL_ONTHEPITCH_SHOTAIM
#define _HPP_FOOTBALL_ONTHEPITCH_SHOTAIM

#include <algorithm>
#include <cmath>

#include "base/math/vector3.hpp"

// Preserve the animation's commitment while allowing a small last-moment aim
// correction. GetAngle2D handles wraparound at +/- pi.
inline blunted::Vector3 RefineShotDirection(const blunted::Vector3& committed,
                                            const blunted::Vector3& requested, float maxDeviation) {
  // No usable aim input: keep the committed direction rather than a zero vector.
  if (requested.Get2D().GetLength() < 1e-4f)
    return committed;
  const float angle = requested.Get2D().GetAngle2D(committed.Get2D());
  const float limit = std::max(0.0f, maxDeviation);
  if (std::fabs(angle) <= limit)
    return requested;
  return committed.GetRotated2D(std::clamp(angle, -limit, limit));
}

enum class ShotStyle { Normal, Chip, Finesse };

inline ShotStyle ResolveShotStyle(bool chip, bool finesse) {
  return chip ? ShotStyle::Chip : (finesse ? ShotStyle::Finesse : ShotStyle::Normal);
}

// Compute goal-assisted horizontal shot direction.
// Pulls forward/diagonal shots inside the goal frame (68% of half-width) while
// preserving deliberate backward clearances.
inline blunted::Vector3 ComputeAssistedShotDirection(const blunted::Vector3& playerPos,
                                                     const blunted::Vector3& playerMovement,
                                                     const blunted::Vector3& inputDirection,
                                                     int teamSide, float pitchHalfWidth,
                                                     float goalHalfWidth, float autoDirectionBias) {
  blunted::Vector3 manualDirection = inputDirection;
  blunted::Vector3 goalPos(static_cast<float>(teamSide) * -pitchHalfWidth, 0.0f, 0.0f);
  blunted::Vector3 anticipatedPos = playerPos + playerMovement * 0.12f;
  blunted::Vector3 toGoal = (goalPos - anticipatedPos)
                                .GetNormalized(blunted::Vector3(static_cast<float>(-teamSide), 0.0f, 0.0f));

  const float relAngle = toGoal.GetAngle2D(inputDirection);
  float sideFactor = blunted::clamp((relAngle / blunted::pi) / 0.55f, -1.0f, 1.0f);
  sideFactor = std::pow(std::fabs(sideFactor), 0.9f) *
               static_cast<float>(blunted::signSide(sideFactor));

  goalPos.coords[1] = sideFactor * goalHalfWidth * 0.86f * static_cast<float>(teamSide);
  blunted::Vector3 autoDirection = (goalPos - anticipatedPos).GetNormalized(toGoal);

  // Pull general forward/diagonal shots cleanly onto the goal frame: since
  // autoDirection already encodes left/right corner placement inside the posts,
  // double-blending raw orthogonal stick input at full weight would pull long
  // shots outside the post.
  float effectiveBias = blunted::clamp(autoDirectionBias, 0.0f, 1.0f);
  if (effectiveBias >= 0.7f && std::fabs(relAngle) < 0.72f * blunted::pi) {
    effectiveBias = 1.0f;
  } else if (effectiveBias > 0.05f && std::fabs(relAngle) < 0.72f * blunted::pi) {
    effectiveBias = std::max(effectiveBias, 0.78f);
  }

  return (manualDirection * (1.0f - effectiveBias) + autoDirection * effectiveBias)
      .GetNormalized(inputDirection);
}

// Compute PES 2013-style vertical launch slope so shots lift naturally toward
// upper/mid corners or driven low near the post instead of always hugging the turf.
inline float ComputePes13ShotElevation(float desiredPower, float distToGoal, float ballZ,
                                       float shotSpeed, ShotStyle style, float shooterSkill,
                                       float roll01) {
  const float p = std::clamp(desiredPower, 0.0f, 1.0f);
  const float skill = std::clamp(shooterSkill, 0.0f, 1.0f);
  const float roll = std::clamp(roll01, 0.0f, 1.0f);
  const float dist = std::max(4.0f, distToGoal);

  if (style == ShotStyle::Chip) {
    return std::clamp(0.38f + p * 0.10f + roll * 0.04f, 0.34f, 0.56f);
  }

  float targetZ = 1.65f;
  if (style == ShotStyle::Finesse) {
    // PES 2013 R2 Plaseli Sut: controlled curling arc; still lifts over bar if severely over-held.
    const float overHold = std::max(0.0f, p - 0.84f) / 0.16f;
    targetZ = 1.44f + p * 0.48f + roll * 0.28f + overHold * (1.25f - skill * 0.45f);
  } else if (p < 0.32f) {
    // Light tap: low/mid driven placement toward the bottom corners (~0.35..1.15m)
    targetZ = 0.35f + (p / 0.32f) * 0.45f + roll * 0.42f;
  } else if (p <= 0.84f) {
    // Sweet-spot sensitive press ("biraz fazla basarsa hizli ve kaleye"):
    // rockets into mid-to-top bins inside the 2.44m crossbar!
    const float t = (p - 0.32f) / 0.52f;
    if (roll < 0.14f) {
      targetZ = 0.52f + (roll / 0.14f) * 0.48f;
    } else {
      targetZ = 1.18f + t * 0.62f + roll * (0.34f + (1.0f - skill) * 0.06f);
    }
  } else {
    // Over-charged full power ("fazla basarsa top disariya ciksin"):
    // rockets soar high — 0.84->2.25m climbing to 3.5..4.4m at full gauge!
    const float over = (p - 0.84f) / 0.16f;
    const float skillControl = 1.0f - skill * 0.30f;
    targetZ = 2.15f + over * (1.65f + roll * 0.75f) * skillControl;
  }

  // Compensate quadratic air drag so long-range shots arrive aloft at the goal line.
  constexpr float kDrag = 0.015f;
  const float v = std::max(14.0f, shotSpeed);
  const float flightT =
      std::clamp((std::exp(kDrag * std::min(dist, 42.0f)) - 1.0f) / (kDrag * v), 0.18f, 1.85f);
  const float gravityDrop = 0.5f * 9.81f * flightT * flightT * (1.0f + 0.10f * kDrag * dist);
  const float slope = (targetZ - ballZ + gravityDrop) / dist;
  const float maxSlope = (p > 0.84f) ? 0.62f : 0.48f;
  return std::clamp(slope, 0.06f, maxSlope);
}

#endif
