#include "humancontroller.hpp"

#include <algorithm>

#include "../../../main.hpp"
#include "../../../managers/usereventmanager.hpp"
#include "../../AIsupport/AIfunctions.hpp"
#include "../../humanspeed.hpp"
#include "../../playercontrolsettings.hpp"

HumanController::HumanController(Match* match, IHIDevice* hid) : PlayerController(match), hid(hid) {
  Reset();
}

HumanController::~HumanController() {}

void HumanController::SetPlayer(PlayerBase* player) {
  sprintTap.Reset();
  switchModifier.Reset();
  lastSwitchTime_ms = match->GetActualTime_ms();

  PlayerController::SetPlayer(player);
}

void HumanController::RequestCommand(PlayerCommandQueue& commandQueue) {
  CastPlayer()->SetDesiredTimeToBall_ms(0);

  _Preprocess();  // calculate some variables

  // human input

  Vector3 rawInputDirection;
  float rawInputVelocityFloat = 0;
  _GetHidInput(rawInputDirection, rawInputVelocityFloat);
  _SetInput(rawInputDirection, rawInputVelocityFloat);

  // clear buffer?

  e_FunctionType functionType = CastPlayer()->GetCurrentFunctionType();
  if (actionMode == 2 &&
      (functionType == e_FunctionType_ShortPass || functionType == e_FunctionType_LongPass ||
       functionType == e_FunctionType_HighPass || functionType == e_FunctionType_Shot) &&
      !CastPlayer()->TouchPending()) {
    actionMode = 0;
    gauge_ms = 0;
    actionBufferTime_ms = 0;
  }

  if (actionMode == 1 &&
      (functionType == e_FunctionType_Sliding || functionType == e_FunctionType_Interfere) &&
      !CastPlayer()->TouchPending()) {
    actionMode = 0;
    gauge_ms = 0;
    actionBufferTime_ms = 0;
  }

  // super cancel (R1 + R2): immediately abort any buffered action or power gauge
  if (IsSuperCancelling()) {
    actionMode = 0;
    gauge_ms = 0;
    actionBufferTime_ms = 0;
  }

  // cancels

  // shot cancel / fake shot
  const bool touchFakeShot =
      (actionButton == e_ButtonFunction_Shot &&
       UserEventManager::GetInstance().PeekTouchShotModifier() == TouchShotModifier::Fake);
  if (actionMode == 2 &&
      (actionButton == e_ButtonFunction_Shot || actionButton == e_ButtonFunction_HighPass) &&
      (hid->GetButton(e_ButtonFunction_ShortPass) || touchFakeShot) && !match->IsInSetPiece()) {
    if (touchFakeShot) {
      UserEventManager::GetInstance().ConsumeTouchShotModifier();
    }
    actionMode = 0;
    gauge_ms = 0;
    actionBufferTime_ms = 0;

    // Classic PES Fake Shot: immediately trigger a sharp cut in the stick direction if on the ball
    if (CastPlayer()->HasPossession() || match->GetDesignatedPossessionPlayer() == CastPlayer()) {
      PlayerCommand fakeShotCut;
      fakeShotCut.desiredFunctionType = e_FunctionType_BallControl;
      fakeShotCut.useDesiredMovement = true;
      fakeShotCut.desiredDirection = inputDirection;
      fakeShotCut.desiredVelocityFloat = dribbleVelocity;
      fakeShotCut.modifier |= e_PlayerCommandModifier_FakeShot;
      commandQueue.push_back(fakeShotCut);
    }
  }

  // cancel action buffer
  if (actionMode == 2 && !match->IsInSetPiece() &&
      (actionBufferTime_ms > 2000 ||
       CastPlayer()->GetTimeNeededToGetToBall_ms() >
           CastPlayer()->GetTimeNeededToGetToBall_previous_ms() + 700 ||
       (CastPlayer()->GetCurrentFunctionType() == e_FunctionType_Interfere))) {
    actionMode = 0;
    gauge_ms = 0;
    actionBufferTime_ms = 0;
  }
  if (actionMode == 2 && match->IsInSetPiece() && actionBufferTime_ms > 600) {
    actionMode = 0;
    gauge_ms = 0;
    actionBufferTime_ms = 0;
  }

  // cancel pressure and such
  if (actionMode == 1 && actionBufferTime_ms > 1000) {
    actionMode = 0;
    gauge_ms = 0;
    actionBufferTime_ms = 0;
  }

  // execute buffer?

  if (actionMode == 2) {
    const int btnSens = std::clamp(GetConfiguration()->GetInt("gameplay_button_sensitivity", 0), 0, 2);
    const bool instantShot = GetConfiguration()->GetBool("gameplay_instant_shot", false);
    const bool instantPass = GetConfiguration()->GetBool("gameplay_instant_pass", false);
    const bool isPassBtn = (actionButton == e_ButtonFunction_ShortPass ||
                            actionButton == e_ButtonFunction_LongPass ||
                            actionButton == e_ButtonFunction_HighPass);
    const bool isShotBtn = (actionButton == e_ButtonFunction_Shot);
    const bool triggerInstant =
        (btnSens >= 2) || (instantShot && isShotBtn) || (instantPass && isPassBtn);
    const int maxHoldMs = (btnSens == 1) ? 320 : 500;

    if (triggerInstant || !hid->GetButton(actionButton) ||
        (hid->GetButton(actionButton) &&
         gauge_ms >
             maxHoldMs) ||  // allow anim to kick in before queue is complete (before button is released),
                            // it will usually touch ball after the remaining time anyway, so we still
                            // have time to add more power, yet still respond as fast as possible
        (!CastPlayer()->HasPossession() && !match->IsInSetPiece() && actionBufferTime_ms > 0)) {
      float gaugeFactor = 0.0f;
      if (triggerInstant && hid->GetButton(actionButton) && gauge_ms < 80) {
        if (isShotBtn) {
          const float distToGoal =
              fabs(pitchHalfW * -team->GetSide() - player->GetPosition().coords[0]);
          gaugeFactor = clamp(0.46f + (distToGoal / 45.0f) * 0.34f, 0.46f, 0.80f);
        } else if (actionButton == e_ButtonFunction_ShortPass) {
          gaugeFactor = 0.36f;
        } else if (actionButton == e_ButtonFunction_LongPass) {
          gaugeFactor = 0.54f;
        } else {
          gaugeFactor = 0.64f;
        }
        dispatchedGauge_ms = static_cast<int>(gaugeFactor * 1000.0f);
      } else if (btnSens == 1) {
        const int baseTime_ms = 25;
        gaugeFactor =
            clamp(((gauge_ms - baseTime_ms) / 700.0f) * 1.35f, 0.22f, 1.0f);
        dispatchedGauge_ms = gauge_ms;
      } else {
        const int baseTime_ms =
            60;  // substract a little because we can't really press a button shorter than this
        gaugeFactor = (gauge_ms - baseTime_ms) * (1.0f / float(1000 - baseTime_ms));
        gaugeFactor = clamp(gaugeFactor, 0.0f, 1.0f);
        // The command's power is fixed once its animation is selected, so the
        // HUD shows this value from here on rather than the still-growing gauge.
        dispatchedGauge_ms = gauge_ms;
      }

      // action button released!

      const bool isTakingThrowIn =
          match->IsInSetPiece() && team->GetController()->GetPieceTaker() == player &&
          team->GetController()->GetSetPieceType() == e_SetPiece_ThrowIn;
      auto sanitizeThrowInDir = [this, isTakingThrowIn](Vector3 dir) {
        if (!isTakingThrowIn)
          return dir;
        const float sideSign = (player->GetPosition().coords[1] >= 0.0f) ? 1.0f : -1.0f;
        Vector3 clean = dir.Get2D().GetNormalized(Vector3(0.0f, -sideSign, 0.0f));
        if (clean.coords[1] * sideSign > -0.15f) {
          clean.coords[1] = -sideSign * 0.40f;
          clean = clean.Get2D().GetNormalized(Vector3(0.0f, -sideSign, 0.0f));
        }
        return clean;
      };

      // force set piece methods
      if (match->IsInSetPiece() && team->GetController()->GetPieceTaker() == player &&
          team->GetController()->GetSetPieceType() == e_SetPiece_KickOff) {
        PlayerCommand command;

        command.desiredFunctionType = e_FunctionType_ShortPass;
        command.touchInfo.autoDirectionBias = 1.0f;
        command.touchInfo.autoPowerBias = 1.0f;
        command.touchInfo.inputDirection = player->GetDirectionVec();  // dud
        command.touchInfo.inputPower = 0.1f;                           // dud

        Vector3 desiredTargetPosition = player->GetPosition() + player->GetDirectionVec() * 1.0f;
        command.touchInfo.forcedTargetPlayer =
            AI_GetClosestPlayer(team, desiredTargetPosition, false, CastPlayer());

        AI_GetPass(CastPlayer(), command.desiredFunctionType, command.touchInfo.inputDirection,
                   command.touchInfo.inputPower, command.touchInfo.autoDirectionBias,
                   command.touchInfo.autoPowerBias, command.touchInfo.desiredDirection,
                   command.touchInfo.desiredPower, command.touchInfo.targetPlayer,
                   command.touchInfo.forcedTargetPlayer);

        commandQueue.push_back(command);

      } else if (actionButton == e_ButtonFunction_ShortPass) {
        PlayerCommand command;
        command.desiredFunctionType = e_FunctionType_ShortPass;
        command.useDesiredMovement = false;
        command.useDesiredLookAt = false;

        // Classic PES 5/6 1-2 Pass: L1 + ShortPass makes passer break forward dynamically
        if (hid->GetButton(e_ButtonFunction_Switch)) {
          command.modifier |= e_PlayerCommandModifier_OneTwo;
          // The run begins when the pass actually touches the ball.
        }

        float inputPower = clamp(pow(gaugeFactor, 0.7f), 0.01f, 1.0f);
        command.touchInfo.inputDirection = sanitizeThrowInDir(inputDirection);
        command.touchInfo.inputPower = inputPower;
        command.touchInfo.autoDirectionBias = GetConfiguration()->GetReal(
            "gameplay_shortpass_autodirection", _default_ShortPass_AutoDirection);
        command.touchInfo.autoPowerBias = GetConfiguration()->GetReal(
            "gameplay_shortpass_autopower", _default_ShortPass_AutoPower);
        AI_GetPass(CastPlayer(), command.desiredFunctionType, command.touchInfo.inputDirection,
                   command.touchInfo.inputPower, command.touchInfo.autoDirectionBias,
                   command.touchInfo.autoPowerBias, command.touchInfo.desiredDirection,
                   command.touchInfo.desiredPower, command.touchInfo.targetPlayer);
        if (isTakingThrowIn && command.touchInfo.desiredPower <= 0.01f)
          command.touchInfo.desiredPower = 0.25f;

        commandQueue.push_back(command);

      } else if (actionButton == e_ButtonFunction_LongPass) {
        PlayerCommand command;
        command.desiredFunctionType = e_FunctionType_LongPass;
        command.useDesiredMovement = false;
        command.useDesiredLookAt = false;

        float inputPower = clamp(pow(gaugeFactor, 0.65f), 0.01f, 1.0f);
        command.touchInfo.inputDirection = sanitizeThrowInDir(inputDirection);
        command.touchInfo.inputPower = inputPower;
        command.touchInfo.autoDirectionBias = GetConfiguration()->GetReal(
            "gameplay_throughpass_autodirection", _default_ThroughPass_AutoDirection);
        command.touchInfo.autoPowerBias = GetConfiguration()->GetReal(
            "gameplay_throughpass_autopower", _default_ThroughPass_AutoPower);
        AI_GetPass(CastPlayer(), command.desiredFunctionType, command.touchInfo.inputDirection,
                   command.touchInfo.inputPower, command.touchInfo.autoDirectionBias,
                   command.touchInfo.autoPowerBias, command.touchInfo.desiredDirection,
                   command.touchInfo.desiredPower, command.touchInfo.targetPlayer);
        if (isTakingThrowIn && command.touchInfo.desiredPower <= 0.01f)
          command.touchInfo.desiredPower = 0.25f;

        commandQueue.push_back(command);

      } else if (actionButton == e_ButtonFunction_HighPass) {
        PlayerCommand command;
        command.desiredFunctionType = e_FunctionType_HighPass;
        command.useDesiredMovement = false;
        command.useDesiredLookAt = false;

        float inputPower = clamp(pow(gaugeFactor, 0.55f), 0.01f, 1.0f);
        command.touchInfo.inputDirection = sanitizeThrowInDir(inputDirection);
        command.touchInfo.inputPower = inputPower;
        command.touchInfo.autoDirectionBias = GetConfiguration()->GetReal(
            "gameplay_highpass_autodirection", _default_HighPass_AutoDirection);
        command.touchInfo.autoPowerBias =
            GetConfiguration()->GetReal("gameplay_highpass_autopower", _default_HighPass_AutoPower);
        AI_GetPass(CastPlayer(), command.desiredFunctionType, command.touchInfo.inputDirection,
                   command.touchInfo.inputPower, command.touchInfo.autoDirectionBias,
                   command.touchInfo.autoPowerBias, command.touchInfo.desiredDirection,
                   command.touchInfo.desiredPower, command.touchInfo.targetPlayer);
        if (isTakingThrowIn && command.touchInfo.desiredPower <= 0.01f)
          command.touchInfo.desiredPower = 0.25f;

        commandQueue.push_back(command);

      } else if (actionButton == e_ButtonFunction_Shot) {
        PlayerCommand command;
        command.desiredFunctionType = e_FunctionType_Shot;
        command.useDesiredMovement = false;
        command.useDesiredLookAt = false;
        command.desiredVelocityFloat =
            inputVelocityFloat;  // this is so we can use sprint/dribble buttons as shot modifiers

        // Classic PES 5/6/2013 Chip Shot (L1) & Controlled Finesse Shot / Plaseli Sut (R2)
        if (hid->GetButton(e_ButtonFunction_Switch)) {
          command.modifier |= e_PlayerCommandModifier_Chip;
        } else if (hid->GetButton(e_ButtonFunction_Dribble) ||
                   hid->GetButton(e_ButtonFunction_Special)) {
          // Controlled finesse shot (R2 + Shot): chip takes precedence when both modifiers held.
          command.modifier |= e_PlayerCommandModifier_Finesse;
        }

        command.touchInfo.inputDirection = inputDirection;
        command.touchInfo.autoDirectionBias =
            GetConfiguration()->GetReal("gameplay_shot_autodirection", _default_Shot_AutoDirection);
        if (GetHIDevice()->GetDeviceType() == e_HIDeviceType_Keyboard)
          command.touchInfo.autoDirectionBias = 1.0f;
        command.touchInfo.desiredDirection = AI_GetShotDirection(
            CastPlayer(), command.touchInfo.inputDirection, command.touchInfo.autoDirectionBias);
        command.touchInfo.desiredPower = clamp(pow(gaugeFactor, 0.6f), 0.01f, 1.0f);

        // PES/FC Timed Finishing bonus when released inside the cyan sweet-spot (62%-74%)
        if (gaugeFactor >= 0.62f && gaugeFactor <= 0.74f &&
            (command.modifier & e_PlayerCommandModifier_Chip) == 0) {
          command.touchInfo.desiredPower =
              clamp(command.touchInfo.desiredPower * 1.12f, 0.68f, 0.96f);
          match->AddExcitementBoost(0.25f, 1200);
          match->SpamMessage("PERFECT SHOT!", 900);
        }

        const TouchShotModifier touchMod = UserEventManager::GetInstance().ConsumeTouchShotModifier();
        if (touchMod == TouchShotModifier::Chip) {
          command.modifier |= e_PlayerCommandModifier_Chip;
        } else if (touchMod == TouchShotModifier::Finesse) {
          command.modifier |= e_PlayerCommandModifier_Finesse;
        } else if (touchMod == TouchShotModifier::Power) {
          command.touchInfo.desiredPower =
              clamp(std::max(command.touchInfo.desiredPower, 0.90f), 0.90f, 1.0f);
        }

        commandQueue.push_back(command);
      }
    }

  } else if (actionMode == 1) {
    if (hid->GetButton(actionButton)) {
      if (actionButton == e_ButtonFunction_Sliding) {
        PlayerCommand command;
        command.desiredFunctionType = e_FunctionType_Sliding;
        command.useDesiredMovement = true;
        command.desiredDirection = inputDirection;
        command.desiredVelocityFloat = inputVelocityFloat;
        command.useDesiredLookAt = true;
        command.desiredLookAt = CastPlayer()->GetPosition() + CastPlayer()->GetMovement() * 0.1f +
                                command.desiredDirection * 10.0f;
        commandQueue.push_back(command);
      }

      if (actionButton == e_ButtonFunction_TeamPressure) {
        team->GetController()->ApplyTeamPressure();
      }

      if (actionButton == e_ButtonFunction_KeeperRush) {
        team->GetController()->ApplyKeeperRush();
      }

    } else {
      // action button released!
      actionMode = 0;
    }
  }

  // set piece swipe-line kick (Free Kick / Corner / Penalty)
  if (match->IsInSetPiece() && team->GetController()->GetPieceTaker() == player) {
    TouchSetPieceKick spKick;
    if (UserEventManager::GetInstance().ConsumeTouchSetPieceKick(spKick)) {
      const Quaternion camRot = match->GetCameraWorldOrientation();
      Vector3 camRight = (camRot * Vector3(1, 0, 0)).Get2D().GetNormalized(Vector3(1, 0, 0));
      Vector3 camUp = (camRot * Vector3(0, 1, 0)).Get2D().GetNormalized(Vector3(0, 1, 0));
      const Vector3 toOppGoal = Vector3(-team->GetSide(), 0, 0);
      Vector3 aimWorld =
          (camRight * spKick.aimDx + camUp * spKick.aimDy).GetNormalized(toOppGoal);

      if (spKick.context == TouchGameplayContext::SetPieceCorner) {
        PlayerCommand command;
        command.desiredFunctionType = e_FunctionType_HighPass;
        command.useDesiredMovement = false;
        command.useDesiredLookAt = false;
        command.touchInfo.inputDirection = aimWorld;
        command.touchInfo.inputPower = clamp(spKick.power, 0.30f, 1.0f);
        command.touchInfo.autoDirectionBias = 0.28f;
        command.touchInfo.autoPowerBias = 0.25f;
        AI_GetPass(CastPlayer(), command.desiredFunctionType, command.touchInfo.inputDirection,
                   command.touchInfo.inputPower, command.touchInfo.autoDirectionBias,
                   command.touchInfo.autoPowerBias, command.touchInfo.desiredDirection,
                   command.touchInfo.desiredPower, command.touchInfo.targetPlayer);
        if (std::fabs(spKick.curve) > 0.14f) {
          command.modifier |= e_PlayerCommandModifier_Finesse;
        }
        commandQueue.push_back(command);
        actionMode = 0;
        gauge_ms = 0;
        actionBufferTime_ms = 0;
        return;
      }

      // Free Kick or Penalty: aim forward toward opponent's goal half
      if (aimWorld.GetDotProduct(toOppGoal) < 0.15f) {
        aimWorld = (aimWorld + toOppGoal * 1.15f).GetNormalized(toOppGoal);
      }
      PlayerCommand command;
      command.desiredFunctionType = e_FunctionType_Shot;
      command.useDesiredMovement = false;
      command.useDesiredLookAt = false;
      command.desiredVelocityFloat = inputVelocityFloat;
      command.touchInfo.inputDirection = aimWorld;
      command.touchInfo.autoDirectionBias =
          (spKick.context == TouchGameplayContext::SetPiecePenalty) ? 0.18f : 0.35f;
      command.touchInfo.desiredDirection = AI_GetShotDirection(
          CastPlayer(), command.touchInfo.inputDirection, command.touchInfo.autoDirectionBias);
      command.touchInfo.desiredPower = clamp(spKick.power, 0.35f, 1.0f);
      if (std::fabs(spKick.curve) > 0.14f) {
        command.modifier |= e_PlayerCommandModifier_Finesse;
      }
      commandQueue.push_back(command);
      actionMode = 0;
      gauge_ms = 0;
      actionBufferTime_ms = 0;
      return;
    }
  }

  // set piece?
  if ((match->IsInSetPiece() && team->GetController()->GetPieceTaker() == player &&
       (actionMode != 2 || (actionMode == 2 && hid->GetButton(actionButton)) ||
        match->GetBallRetainer() == player)) ||
      (match->IsInSetPiece() && team->GetController()->GetPieceTaker() != player &&
       match->GetBallRetainer() == 0)) {
    _SetPieceCommand(commandQueue);
    // if (team->GetController()->GetPieceTaker() == player) printf("waiting to take set piece!\n");
    // if (team->GetController()->GetPieceTaker() != player) printf("waiting for teammate to take
    // set piece!\n");
    return;
  }

  // delay direction input until we have chosen a steady direction.
  // this is because humans can only move an analog stick so fast, and we don't want requeues to
  // happen mid-analogstick-movement.
  Vector3 inputDirectionSaveNonsteady = inputDirection;
  // SetGreenDebugPilon(player->GetPosition() + inputDirection * (inputVelocityFloat * 0.5f +
  // 0.5f));
  inputDirection = steadyDirection;
  // SetBlueDebugPilon(player->GetPosition() + inputDirection * (inputVelocityFloat * 0.5f + 0.6f));

  if (match->IsInPlay() && !match->IsInSetPiece() && !IsSuperCancelling()) {
    bool idleTurnToOpponentGoal = false;
    bool knockOn =
        sprintTap.Consume() || UserEventManager::GetInstance().ConsumeTouchSkillMove();
    if (hid->GetButton(e_ButtonFunction_Dribble)) {
      idleTurnToOpponentGoal = true;
      // R2 + sharp direction cut triggers signature PES skill move boost
      // (amplified for players holding S06/S07/S08 skill cards)
      static unsigned long lastSkillMove_ms = 0;
      const unsigned long now_ms = match->GetActualTime_ms();
      if (CastPlayer()->HasPossession() && inputVelocityFloat > 0.35f &&
          now_ms > lastSkillMove_ms + 1400UL) {
        const float cutDot = CastPlayer()->GetDirectionVec().GetDotProduct(inputDirection);
        if (cutDot < 0.55f) {
          knockOn = true;
          lastSkillMove_ms = now_ms;
          const bool hasS06 = CastPlayer()->HasSkillCard(SkillCard::S06_ShoulderFeint);
          const bool hasS07 = CastPlayer()->HasSkillCard(SkillCard::S07_TurningSkills);
          const bool hasS08 = CastPlayer()->HasSkillCard(SkillCard::S08_FlipFlap);
          if (hasS08) {
            match->SpamMessage("ELASTICO!", 800);
            match->AddExcitementBoost(0.28f, 1100);
          } else if (hasS07 && cutDot < -0.25f) {
            match->SpamMessage("ROULETTE!", 800);
            match->AddExcitementBoost(0.26f, 1100);
          } else if (hasS06) {
            match->SpamMessage("STEPOVER!", 800);
            match->AddExcitementBoost(0.24f, 1000);
          }
        }
      }
    }

    // special adapted input for ballcontrol and trap, when we have shoot/pass buffers
    Vector3 inputDirectionSave2 = inputDirection;
    float inputVelocitySave2 = inputVelocityFloat;
    if (actionMode == 2) {
      float dot = CastPlayer()->GetDirectionVec().GetDotProduct(inputDirection) * 0.5f +
                  0.5f;  // todo: test
      if (CastPlayer()->GetEnumVelocity() != e_Velocity_Idle) {
        inputDirection =
            (CastPlayer()->GetDirectionVec() * 1.0f + inputDirection * 0.0f)
                .GetNormalized(inputDirection);  // want inputdirection to be biggest, so we won't
                                                 // stubbornly fail to do 180s
      }
      dot = pow(dot, 1.5f);  // prefer braking, even on slight angles
      dot = dot * 0.8f + 0.2f;
      dot *= 0.9f;  // else, <=walk-anims may never work (backheels and such)
      inputVelocityFloat = CastPlayer()->GetFloatVelocity() * dot;
    }

    // ball control?
    bool keepCurrentBodyDirection = false;
    // sidestep dribble disabled for now, too quirky: if (hid->GetButton(e_ButtonFunction_Dribble))
    // keepCurrentBodyDirection = true;
    _BallControlCommand(commandQueue, idleTurnToOpponentGoal, knockOn, true,
                        keepCurrentBodyDirection);

    // trap?
    _TrapCommand(commandQueue, idleTurnToOpponentGoal, knockOn);

    // reload original input
    if (actionMode == 2) {
      inputDirection = inputDirectionSave2;
      inputVelocityFloat = inputVelocitySave2;
    }

    // interfere?
    bool byAnyMeans = false;
    if (hid->GetButton(e_ButtonFunction_Pressure))
      byAnyMeans = true;
    _InterfereCommand(commandQueue, byAnyMeans);
  }

  // movement
  bool forceMagnet = false;
  bool extraHaste = false;
  if (!IsSuperCancelling()) {
    if (actionMode != 2 && hid->GetButton(e_ButtonFunction_Pressure)) {
      forceMagnet = true;
      extraHaste = true;
      inputVelocityFloat = std::max(
          inputVelocityFloat, ReadConfiguredHumanSpeed(*GetConfiguration(), HumanSpeedType::Sprint));
    }
    if (actionMode == 2) {
      forceMagnet = true;
      extraHaste = true;
    }
  }
  _MovementCommand(commandQueue, forceMagnet, extraHaste);

  if (commandQueue.size() > 0) {
    PlayerCommand& command = commandQueue.at(commandQueue.size() - 1);
    assert(command.desiredFunctionType ==
           e_FunctionType_Movement);  // make sure this is the movement command (is probably
                                      // guaranteed, check out _MovementCommand)

    // Classic PES 5/6 Super Cancel: direct unassisted manual movement vector
    if (IsSuperCancelling()) {
      command.desiredDirection = inputDirection;
      command.desiredVelocityFloat = inputVelocityFloat;
      command.strictMovement = e_StrictMovement_True;
    }
  }

  // reload original input
  inputDirection = inputDirectionSaveNonsteady;
}

void HumanController::Process() {
  // just doesn't work so well (fixes the 'humans can't change stick pos instantly' problem, but
  // introduces too much lag). maybe revisit/update later
  bool enableSteadyDirectionSystem = false;

  PlayerController::Process();

  // A new action starts with an uncommitted gauge.
  if (actionMode != 2)
    dispatchedGauge_ms = -1;

  // Defensive (mode 1) actions end when their button is released. Otherwise
  // this waited for the next animation requeue, and an attacking press made
  // in the meantime (e.g. a shot right after winning the ball) was dropped.
  if (actionMode == 1) {
    if (actionButton == e_ButtonFunction_Pressure &&
        hid->GetButton(e_ButtonFunction_TeamPressure)) {
      actionButton = e_ButtonFunction_TeamPressure;
    }
    if (!hid->GetButton(actionButton)) {
      actionMode = 0;
      actionBufferTime_ms = 0;
    }
  }

  Vector3 currentDirection;
  float dud;
  _GetHidInput(currentDirection, dud);
  radian angle = fabs(currentDirection.GetAngle2D(previousDirection));
  previousDirection = currentDirection;

  // only set steadydirection if angle is small (= human probably reaching his intended direction)
  // or very large (= maybe the stick has been in deadzone space; humans can't move this fast)
  if (enableSteadyDirectionSystem) {
    if (angle < 0.01f * pi || angle > 0.65f * pi ||
        (match->GetActualTime_ms() - lastSteadyDirectionSnapshotTime_ms) > 100) {
      steadyDirection = currentDirection;
      lastSteadyDirectionSnapshotTime_ms = match->GetActualTime_ms();
    }
  } else {
    steadyDirection = currentDirection;
    lastSteadyDirectionSnapshotTime_ms = match->GetActualTime_ms();
  }

  _CalculateSituation();

  const PlayerSwitchMode switchMode = ReadConfiguredPlayerSwitchMode(*GetConfiguration());
  const bool fullyManualSwitching = switchMode == PlayerSwitchMode::FullyManual;
  const bool passCallPressed =
      ShouldCallForPass(switchMode, match->IsInPlay(), match->IsInSetPiece(),
                        CastPlayer() == match->GetDesignatedPossessionPlayer(),
                        team->HasPossession(), hid->GetButton(e_ButtonFunction_ShortPass),
                        hid->GetPreviousButtonState(e_ButtonFunction_ShortPass));
  if (passCallPressed && !IsSuperCancelling())
    team->GetController()->RequestPass(CastPlayer());

  // action?

  if (actionMode == 0 && !passCallPressed && !IsSuperCancelling() &&
      (!match->IsInSetPiece() || team->GetController()->GetPieceTaker() == player)) {
    // todo: clean this up

    // what is the context: do we want defend buttons or pass/shot buttons?
    float possessionContext = possessionAmount - 1.0f;
    const bool takingSetPiece =
        match->IsInSetPiece() && team->GetController()->GetPieceTaker() == player;
    if (takingSetPiece || match->GetDesignatedPossessionPlayer() == player) {
      // The set piece taker always gets the pass/shot buttons: in the defensive
      // context every action is disabled during set pieces, so a taker who was
      // not the designated possession player could never take it and the match
      // waited forever (seen with a Player-mode footballer taking a corner).
      possessionContext = 1.0f;  // new (keeper was allowed doing slidings before free kick
                                 // sometimes lol, sign something was wrong)
    } else {
      // in situations where we aren't the designated player, we sometimes still want to do ball
      // stuff, because we could try to extend our leg to pass, for example
      if (hid->GetButton(e_ButtonFunction_ShortPass))
        possessionContext += 0.15f;  // todo: bug: the logic of these weighings are based on the
                                     // default 'pes' button settings.. need to take into account
                                     // the defensive function of the buttons as well
      if (hid->GetButton(e_ButtonFunction_LongPass))
        possessionContext += 0.15f;
      if (hid->GetButton(e_ButtonFunction_Shot))
        possessionContext += 0.15f;

      if (hid->GetButton(e_ButtonFunction_Pressure))
        possessionContext -= 0.15f;
      if (hid->GetButton(e_ButtonFunction_Sliding))
        possessionContext -= 0.15f;
      if (hid->GetButton(e_ButtonFunction_TeamPressure))
        possessionContext -= 0.15f;

      if (match->GetBall()->Predict(0).coords[2] > 1.5f)
        possessionContext += 0.2f;
    }

    if (possessionContext < 0.0f) {
      bool allowPressure = true;
      bool allowSliding = true;
      bool allowTeamPressure = true;
      bool allowKeeperRush = true;

      if (match->IsInSetPiece()) {
        allowPressure = false;
        allowSliding = false;
        allowTeamPressure = false;
        allowKeeperRush = false;
      }

      if (hid->GetButton(e_ButtonFunction_Pressure) &&
          !hid->GetPreviousButtonState(e_ButtonFunction_Pressure) && allowPressure) {
        actionMode = 1;
        actionButton = e_ButtonFunction_Pressure;
      }

      if (hid->GetButton(e_ButtonFunction_Sliding) &&
          !hid->GetPreviousButtonState(e_ButtonFunction_Sliding) &&
          allowSliding) {  // we don't want high passes to turn into slidings
        actionMode = 1;
        actionButton = e_ButtonFunction_Sliding;
      }

      if (hid->GetButton(e_ButtonFunction_TeamPressure) &&
          !hid->GetPreviousButtonState(e_ButtonFunction_TeamPressure) && allowTeamPressure) {
        actionMode = 1;
        actionButton = e_ButtonFunction_TeamPressure;
      }

      if (hid->GetButton(e_ButtonFunction_KeeperRush) &&
          !hid->GetPreviousButtonState(e_ButtonFunction_KeeperRush) && allowKeeperRush) {
        actionMode = 1;
        actionButton = e_ButtonFunction_KeeperRush;
      }

    } else {
      bool allowShortPass = true;
      bool allowLongPass = true;
      bool allowHighPass = true;
      bool allowShot = true;

      if (team->GetController()->GetPieceTaker() == player &&
          team->GetController()->GetSetPieceType() == e_SetPiece_ThrowIn) {
        allowShot = false;
      }

      if (hid->GetButton(e_ButtonFunction_ShortPass) &&
          !hid->GetPreviousButtonState(e_ButtonFunction_ShortPass) && allowShortPass) {
        actionMode = 2;
        actionButton = e_ButtonFunction_ShortPass;
        gauge_ms = 10;
      }

      if (hid->GetButton(e_ButtonFunction_LongPass) &&
          !hid->GetPreviousButtonState(e_ButtonFunction_LongPass) && allowLongPass) {
        actionMode = 2;
        actionButton = e_ButtonFunction_LongPass;
        gauge_ms = 10;
      }

      if (hid->GetButton(e_ButtonFunction_HighPass) &&
          !hid->GetPreviousButtonState(e_ButtonFunction_HighPass) && allowHighPass) {
        actionMode = 2;
        actionButton = e_ButtonFunction_HighPass;
        gauge_ms = 10;
      }

      if (hid->GetButton(e_ButtonFunction_Shot) &&
          !hid->GetPreviousButtonState(e_ButtonFunction_Shot) && allowShot) {
        actionMode = 2;
        actionButton = e_ButtonFunction_Shot;
        gauge_ms = 10;
      }
    }
  }

  if (actionMode == 2) {
    if ((actionButton == e_ButtonFunction_ShortPass ||
         actionButton == e_ButtonFunction_LongPass) &&
        hid->GetButton(e_ButtonFunction_HighPass)) {
      actionButton = e_ButtonFunction_HighPass;
    }
    if (hid->GetButton(actionButton)) {
      gauge_ms += 10;
      gauge_ms = clamp(gauge_ms, 10, 1000);
      actionBufferTime_ms = 0;
    } else {
      // button released, stay in this actionMode until actionBufferTime_ms becomes too big
      actionBufferTime_ms += 10;
    }
  }

  sprintTap.Update(match->GetActualTime_ms(),
                   hid->GetButton(e_ButtonFunction_Sprint) &&
                       !hid->GetPreviousButtonState(e_ButtonFunction_Sprint),
                   match->IsInPlay() && !match->IsInSetPiece() && !IsSuperCancelling());
  const bool requestRun = switchModifier.Update(
      hid->GetButton(e_ButtonFunction_Switch), hid->GetPreviousButtonState(e_ButtonFunction_Switch),
      actionMode != 0, match->GetActualTime_ms());
  if (requestRun && !fullyManualSwitching && !IsSuperCancelling() && hasPossession)
    team->GetController()->ApplyAttackingRun();
}

bool HumanController::IsSuperCancelling() const {
  return hid && hid->GetButton(e_ButtonFunction_Sprint) && hid->GetButton(e_ButtonFunction_Dribble);
}

float HumanController::GetGaugeFactor() const {
  if (actionMode != 2)
    return 0.0f;
  int baseTime_ms = 60;
  const int shownGauge_ms =
      (dispatchedGauge_ms >= 0) ? std::min(gauge_ms, dispatchedGauge_ms) : gauge_ms;
  float factor = (shownGauge_ms - baseTime_ms) * (1.0f / float(1000 - baseTime_ms));
  return clamp(factor, 0.0f, 1.0f);
}

Vector3 HumanController::GetDirection() {
  Vector3 direction = CastPlayer()->GetDirectionVec();
  return hid->GetDirection().GetNormalized(direction);
}

float HumanController::GetFloatVelocity() {
  Vector3 rawInputDirection;
  float rawInputVelocityFloat = 0;
  _GetHidInput(rawInputDirection, rawInputVelocityFloat);
  return rawInputVelocityFloat;
}

int HumanController::GetReactionTime_ms() {
  return IController::GetReactionTime_ms();  // already have human reaction time to contend with
}

void HumanController::Reset() {
  actionMode = 0;
  gauge_ms = 0;
  dispatchedGauge_ms = -1;
  actionButton = e_ButtonFunction_ShortPass;
  actionBufferTime_ms = 0;

  sprintTap.Reset();
  switchModifier.Reset();

  lastSwitchTime_ms = -10000;
  lastSwitchTimeDuration_ms = 300;

  lastSteadyDirectionSnapshotTime_ms = 0;
  steadyDirection = Vector3(0, -1, 0);
  previousDirection = Vector3(0, -1, 0);

  fadingTeamPossessionAmount = 1.0;
}

void HumanController::_GetHidInput(Vector3& rawInputDirection, float& rawInputVelocityFloat) {
  rawInputDirection = hid->GetDirection();
  float stickLen = rawInputDirection.GetLength();
  const float sprintSpeed = ReadConfiguredHumanSpeed(*GetConfiguration(), HumanSpeedType::Sprint);
  const bool pressureSprint = !IsSuperCancelling() &&
                              hid->GetButton(e_ButtonFunction_Pressure) &&
                              !hid->GetButton(e_ButtonFunction_Dribble);

  if (stickLen < analogStickDeadzone) {
    rawInputDirection = CastPlayer()->GetDirectionVec();
    rawInputVelocityFloat = pressureSprint ? sprintSpeed : idleVelocity;
  } else {
    float runSpeed = ReadConfiguredHumanSpeed(*GetConfiguration(), HumanSpeedType::Run);
    float slowDribbleSpeed =
        ReadConfiguredHumanSpeed(*GetConfiguration(), HumanSpeedType::SlowDribble);

    if (hid->GetButton(e_ButtonFunction_Sprint) || pressureSprint) {
      rawInputVelocityFloat = sprintSpeed;
    } else if (hid->GetButton(e_ButtonFunction_Dribble)) {
      rawInputVelocityFloat = slowDribbleSpeed;
    } else if (!UsesFullyManualPlayerSwitching(*GetConfiguration()) &&
               switchModifier.ShouldBrake(hid->GetButton(e_ButtonFunction_Switch), actionMode != 0,
                                          match->GetActualTime_ms()) &&
               match->GetDesignatedPossessionPlayer() == CastPlayer()) {
      rawInputVelocityFloat = idleVelocity;
    } else {
      // Analog stick modulation: gentle stick displacement enables fine close control
      const float analogRange = 0.75f - analogStickDeadzone;
      if (analogRange > 0.001f && stickLen < 0.75f) {
        float safeDivisor = analogRange > 0.001f ? analogRange : 1.0f;
        float analogRatio = clamp((stickLen - analogStickDeadzone) / safeDivisor, 0.0f, 1.0f);
        rawInputVelocityFloat = slowDribbleSpeed + analogRatio * (runSpeed - slowDribbleSpeed);
      } else {
        rawInputVelocityFloat = runSpeed;
      }
    }
    assert(rawInputDirection.GetLength() > 0.001f);
    rawInputDirection.Normalize();  // hid should do this, but still
  }

  if (!IsSuperCancelling() && GetLastSwitchBias() > 0.0f) {
    float switchInfluence = 0.5f;
    float switchBias = pow(GetLastSwitchBias(), 0.7f);
    Vector3 currentMovement = player->GetDirectionVec() * player->GetFloatVelocity();
    Vector3 manualMovement = rawInputDirection * rawInputVelocityFloat;
    Vector3 resultMovement = currentMovement * switchBias * switchInfluence +
                             manualMovement * (1.0f - switchBias * switchInfluence);
    rawInputDirection = resultMovement.GetNormalized(rawInputDirection);
    rawInputVelocityFloat = resultMovement.GetLength();
  }
}
