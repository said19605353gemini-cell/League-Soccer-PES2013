#include "default_mid.hpp"

#include "../../../../../main.hpp"

DefaultMidfieldStrategy::DefaultMidfieldStrategy(ElizaController* controller)
    : Strategy(controller) {
  name = "default midfield";
}

DefaultMidfieldStrategy::~DefaultMidfieldStrategy() {}

void DefaultMidfieldStrategy::RequestInput(const MentalImage* mentalImage, Vector3& direction,
                                           float& velocity) {
  bool offensiveComponents = true;
  bool defensiveComponents = true;
  bool laziness = true;

  Vector3 desiredPosition_static =
      team->GetController()->GetAdaptedFormationPosition(CastPlayer(), false);
  Vector3 desiredPosition_dynamic =
      team->GetController()->GetAdaptedFormationPosition(CastPlayer(), true);
  float actionDistance = NormalizedClamp(
      player->GetPosition().GetDistance(match->GetDesignatedPossessionPlayer()->GetPosition()),
      15.0f, 20.0f);
  float staticPositionBias = curve(
      0.9f * actionDistance,
      1.0f);  // lower values = swap position with other players' formation positions more easily
  if (CastPlayer()->HasPlayingStyle(PlayingStyleCard::P14_FreeRoaming))
    staticPositionBias *= 0.58f;
  Vector3 desiredPosition = desiredPosition_static * staticPositionBias +
                            desiredPosition_dynamic * (1.0f - staticPositionBias);

  if (offensiveComponents) {
    // support position
    float attackBias =
        NormalizedClamp((controller->GetFadingTeamPossessionAmount() - 0.5f) * 1.0f, 0.1f, 0.7f);
    if (CastPlayer()->HasPlayingStyle(PlayingStyleCard::P02_AnchorMan)) {
      attackBias *= 0.35f;
    } else if (CastPlayer()->HasPlayingStyle(PlayingStyleCard::P08_BoxToBox)) {
      attackBias = clamp(attackBias + 0.16f, 0.1f, 0.85f);
    } else if (CastPlayer()->HasPlayingStyle(PlayingStyleCard::P01_ClassicNo10)) {
      attackBias *= 0.78f;
    }
    bool makeRun = false;
    if (attackBias > 0.9f) {
      if (team->GetController()->GetEndApplyAttackingRun_ms() > match->GetActualTime_ms() &&
          team->GetController()->GetAttackingRunPlayer() == player) {
        makeRun = true;
      }
    }
    if (CastPlayer()->HasPlayingStyle(PlayingStyleCard::P04_DartingRun) && attackBias > 0.42f) {
      makeRun = true;
    }
    Vector3 supportPosition =
        controller->GetSupportPosition_ForceField(mentalImage, desiredPosition, makeRun);
    desiredPosition = desiredPosition * (1.0f - attackBias) + supportPosition * attackBias;
    if (CastPlayer()->HasPlayingStyle(PlayingStyleCard::P02_AnchorMan)) {
      desiredPosition.coords[0] += team->GetSide() * 4.5f;  // hold deeper shield ahead of CBs
    }
    if (CastPlayer()->HasPlayingStyle(PlayingStyleCard::P09_IncisiveRun)) {
      desiredPosition.coords[1] *= 0.76f;
    }
    if (CastPlayer()->HasPlayingStyle(PlayingStyleCard::P07_EarlyCross)) {
      desiredPosition.coords[1] *= 1.10f;
    }
  }

  if (defensiveComponents) {
    float mindset = AI_GetMindSet(CastPlayer()->GetDynamicFormationEntry().role);
    float defWeight =
        pow(clamp(1.5f - mindset - controller->GetFadingTeamPossessionAmount(), 0.0f, 1.0f), 0.7f);
    if (CastPlayer()->HasPlayingStyle(PlayingStyleCard::P02_AnchorMan) ||
        CastPlayer()->HasPlayingStyle(PlayingStyleCard::P11_Enforcer)) {
      defWeight = clamp(defWeight * 1.30f + 0.15f, 0.0f, 1.0f);
    } else if (CastPlayer()->HasPlayingStyle(PlayingStyleCard::P08_BoxToBox) ||
               CastPlayer()->HasPlayingStyle(PlayingStyleCard::P18_TrackBack)) {
      defWeight = clamp(defWeight * 1.25f + 0.12f, 0.0f, 1.0f);
    }
    controller->AddDefensiveComponent(desiredPosition, defWeight);

    // offside trap (used to be applied before AddDefensiveComponent)
    team->GetController()->ApplyOffsideTrap(desiredPosition);
  }

  direction = (desiredPosition - player->GetPosition()).GetNormalized(player->GetDirectionVec());
  float desiredVelocity =
      (desiredPosition - player->GetPosition()).GetLength() * distanceToVelocityMultiplier;

  // laziness
  if (laziness)
    desiredVelocity = controller->GetLazyVelocity(desiredVelocity);

  desiredVelocity = clamp(desiredVelocity, 0, sprintVelocity);

  velocity = desiredVelocity;
}
