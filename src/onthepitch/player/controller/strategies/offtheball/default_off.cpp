#include "default_off.hpp"

#include "../../../../../main.hpp"

DefaultOffenseStrategy::DefaultOffenseStrategy(ElizaController* controller) : Strategy(controller) {
  name = "default offense";
}

DefaultOffenseStrategy::~DefaultOffenseStrategy() {}

void DefaultOffenseStrategy::RequestInput(const MentalImage* mentalImage, Vector3& direction,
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
      0.8f * actionDistance,
      1.0f);  // lower values = swap position with other players' formation positions more easily
  if (CastPlayer()->HasPlayingStyle(PlayingStyleCard::P14_FreeRoaming))
    staticPositionBias *= 0.55f;
  Vector3 desiredPosition = desiredPosition_static * staticPositionBias +
                            desiredPosition_dynamic * (1.0f - staticPositionBias);

  if (GetDebugMode() == e_DebugMode_AI && GetDebugOverlay()) {
    int scrX, scrY;
    GetDebugOverlayCoord(match, desiredPosition, scrX, scrY);
    Vector3 color(55, 55, 155);
    if (team->GetID() == 1)
      color.Set(155, 55, 55);
    GetDebugOverlay()->DrawRectangle(scrX - 2, scrY - 2, 4, 4, color);
  }

  if (offensiveComponents) {
    // support position
    float attackBias =
        NormalizedClamp((controller->GetFadingTeamPossessionAmount() - 0.5f) * 1.0f, 0.1f, 0.6f);
    if (CastPlayer()->HasPlayingStyle(PlayingStyleCard::P01_ClassicNo10))
      attackBias *= 0.72f;
    bool makeRun = false;
    if (attackBias > 0.36f) {
      if (team->GetController()->GetEndApplyAttackingRun_ms() > match->GetActualTime_ms() &&
          team->GetController()->GetAttackingRunPlayer() == player) {
        makeRun = true;
      }
      if (CastPlayer()->HasPlayingStyle(PlayingStyleCard::P04_DartingRun) ||
          CastPlayer()->HasPlayingStyle(PlayingStyleCard::P12_GoalPoacher)) {
        makeRun = true;
      }
    }
    Vector3 supportPosition =
        controller->GetSupportPosition_ForceField(mentalImage, desiredPosition, makeRun);
    desiredPosition = desiredPosition * (1.0f - attackBias) + supportPosition * attackBias;

    const float offsideLine = AI_GetOffsideLine(match, mentalImage, abs(team->GetID() - 1), 240);
    if (CastPlayer()->HasPlayingStyle(PlayingStyleCard::P12_GoalPoacher)) {
      const float targetX = offsideLine - (-team->GetSide()) * 0.9f;
      desiredPosition.coords[0] = desiredPosition.coords[0] * 0.65f + targetX * 0.35f;
    }
    if (CastPlayer()->HasPlayingStyle(PlayingStyleCard::P16_FoxInTheBox)) {
      const float boxX = -team->GetSide() * (pitchHalfW - 11.5f);
      desiredPosition.coords[0] = desiredPosition.coords[0] * 0.70f + boxX * 0.30f;
      desiredPosition.coords[1] = clamp(desiredPosition.coords[1], -11.0f, 11.0f);
    }
    if (CastPlayer()->HasPlayingStyle(PlayingStyleCard::P13_DummyRunner)) {
      desiredPosition.coords[1] += signSide(desiredPosition.coords[1]) * 5.0f;
    }
    if (CastPlayer()->HasPlayingStyle(PlayingStyleCard::P09_IncisiveRun)) {
      desiredPosition.coords[1] *= 0.75f;
    }
  }

  if (defensiveComponents) {
    float mindset = AI_GetMindSet(CastPlayer()->GetDynamicFormationEntry().role);
    float defWeight =
        pow(clamp(1.3f - mindset - controller->GetFadingTeamPossessionAmount(), 0.0f, 1.0f), 0.7f);
    if (CastPlayer()->HasPlayingStyle(PlayingStyleCard::P18_TrackBack)) {
      defWeight = clamp(defWeight * 1.45f + 0.18f, 0.0f, 1.0f);
    }
    controller->AddDefensiveComponent(desiredPosition, defWeight);
  }

  if (GetDebugMode() == e_DebugMode_AI && GetDebugOverlay()) {
    int scrX, scrY;
    GetDebugOverlayCoord(match, desiredPosition, scrX, scrY);
    Vector3 color(155, 155, 255);
    if (team->GetID() == 1)
      color.Set(255, 155, 155);
    GetDebugOverlay()->DrawRectangle(scrX - 5, scrY - 5, 10, 10, color);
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
