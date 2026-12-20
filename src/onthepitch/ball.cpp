#include "ball.hpp"

#include <algorithm>
#include <cmath>
#include <filesystem>

#include "../main.hpp"
#include "ballphysics.hpp"
#include "managers/resourcemanagerpool.hpp"
#include "managers/usereventmanager.hpp"
#include "match.hpp"
#include "scene/objectfactory.hpp"
#include "scene/resources/soundbuffer.hpp"
#include "utils/objectloader.hpp"

Ball::Ball(Match* match) : match(match) {
  bounce = 0.62f;          // 1 = full bounce, 0 = no bounce
  linearBounce = 0.06f;    // bigger = more brake force
  drag = 0.015f;           // previously 0.025f; // bigger = more
  friction = 0.04f;        // bigger = more
  linearFriction = 1.38f;  // PES 5/6 ground roll balance
  gravity = -9.81f;
  grassHeight = 0.025f;

  // Weather defaults to calm and dry; a match/season can override it via config
  // or SetWeather() to bend balls in the wind and skid them on a wet pitch.
  weatherWind = Vector3(GetConfiguration()->GetReal("match_wind_x", 0.0f),
                        GetConfiguration()->GetReal("match_wind_y", 0.0f), 0.0f);
  weatherWetness = clamp(GetConfiguration()->GetReal("match_wetness", 0.0f), 0.0f, 1.0f);

  ballTouchesNet = false;

  scene3D = GetScene3D();

  Log(e_Notice, "Ball", "Ball", "Loading ball object");

  ObjectLoader loader;
  const int ballChoice = clamp(GetConfiguration()->GetInt("match_ball", 0), 0, 4);
  static const char* kBallObjects[5] = {
      "media/objects/balls/classic.object",
      "media/objects/balls/champions.object",
      "media/objects/balls/winter.object",
      "media/objects/balls/superlig.object",
      "media/objects/balls/generic.object",
  };
  std::string ballObjPath = kBallObjects[ballChoice];
  if (!std::filesystem::exists(ballObjPath))
    ballObjPath = "media/objects/balls/generic.object";
  ballNode = loader.LoadObject(scene3D, ballObjPath);
  match->GetDynamicNode()->AddNode(ballNode);

  std::list<boost::intrusive_ptr<Geometry>> children;
  ballNode->GetObjects<Geometry>(e_ObjectType_Geometry, children);
  ball = (*children.begin());

  Log(e_Notice, "Ball", "Ball", "Loading ball sounds");

  // ball sound

  boost::intrusive_ptr<Resource<SoundBuffer>> soundBufferRes =
      ResourceManagerPool::GetInstance()
          .GetManager<SoundBuffer>(e_ResourceType_SoundBuffer)
          ->Fetch("media/sounds/ballsound.wav", true, true);
  sound = boost::static_pointer_cast<Sound>(
      ObjectFactory::GetInstance().CreateObject("ballsound", e_ObjectType_Sound));
  scene3D->CreateSystemObjects(sound);
  sound->SetSoundBuffer(soundBufferRes);
  sound->SetGain(0.7f * GetConfiguration()->GetReal("audio_volume", 0.5f));
  sound->SetLoop(false);
  scene3D->AddObject(sound);

  // goal post sound

  soundBufferRes = ResourceManagerPool::GetInstance()
                       .GetManager<SoundBuffer>(e_ResourceType_SoundBuffer)
                       ->Fetch("media/sounds/goalpost_clang.wav", true, true);
  goalpostsound = boost::static_pointer_cast<Sound>(
      ObjectFactory::GetInstance().CreateObject("goalpostsound", e_ObjectType_Sound));
  scene3D->CreateSystemObjects(goalpostsound);
  goalpostsound->SetSoundBuffer(soundBufferRes);
  goalpostsound->SetGain(0.7f * GetConfiguration()->GetReal("audio_volume", 0.5f));
  goalpostsound->SetLoop(false);
  scene3D->AddObject(goalpostsound);

  // net swish sound
  soundBufferRes = ResourceManagerPool::GetInstance()
                       .GetManager<SoundBuffer>(e_ResourceType_SoundBuffer)
                       ->Fetch("media/sounds/net_swish.wav", true, true);
  netSwishSound = boost::static_pointer_cast<Sound>(
      ObjectFactory::GetInstance().CreateObject("netswishsound", e_ObjectType_Sound));
  scene3D->CreateSystemObjects(netSwishSound);
  netSwishSound->SetSoundBuffer(soundBufferRes);
  netSwishSound->SetGain(0.65f * GetConfiguration()->GetReal("audio_volume", 0.5f));
  netSwishSound->SetLoop(false);
  scene3D->AddObject(netSwishSound);

  // power kick sound
  soundBufferRes = ResourceManagerPool::GetInstance()
                       .GetManager<SoundBuffer>(e_ResourceType_SoundBuffer)
                       ->Fetch("media/sounds/kick_power.wav", true, true);
  kickPowerSound = boost::static_pointer_cast<Sound>(
      ObjectFactory::GetInstance().CreateObject("kickpowersound", e_ObjectType_Sound));
  scene3D->CreateSystemObjects(kickPowerSound);
  kickPowerSound->SetSoundBuffer(soundBufferRes);
  kickPowerSound->SetGain(0.65f * GetConfiguration()->GetReal("audio_volume", 0.5f));
  kickPowerSound->SetLoop(false);
  scene3D->AddObject(kickPowerSound);

  CalculatePrediction();
}

Ball::~Ball() {
  match->GetDynamicNode()->DeleteNode(ballNode);
  scene3D->DeleteObject(sound);
  scene3D->DeleteObject(goalpostsound);
  scene3D->DeleteObject(netSwishSound);
  scene3D->DeleteObject(kickPowerSound);
  sound.reset();
  goalpostsound.reset();
  netSwishSound.reset();
  kickPowerSound.reset();
}

void Ball::GetPredictionArray(Vector3* target) {
  std::copy_n(predictions, ballPredictionSize_ms / 10, target);
}

Vector3 Ball::GetMovement() {
  // meters / sec
  return momentum;
}

void Ball::Touch(const Vector3& target) {
  if (positionBuffer.coords[2] < 0.11f)
    positionBuffer.coords[2] = 0.11f;

  knuckleIntensity = 0.0f;
  SetMomentum(target);

  // recalculate prediction
  CalculatePrediction();
  match->UpdateLatestMentalImageBallPredictions();

  match->GetTeam(0)->UpdatePossessionStats();
  match->GetTeam(1)->UpdatePossessionStats();
}

void Ball::SetPosition(const Vector3& target) {
  positionBuffer.Set(target);
  momentum.Set(0);
  knuckleIntensity = 0.0f;
  SetRotation(0, 0, 0, 1.0);
  ballPosHistory.clear();
  previousMomentum = momentum;
  previousPosition = positionBuffer;
}

void Ball::SetMomentum(const Vector3& target) {
  momentum.Set(target);
  CalculatePrediction();
}

void Ball::SetWeather(const Vector3& wind, float wetness) {
  weatherWind = wind;
  weatherWetness = clamp(wetness, 0.0f, 1.0f);
  CalculatePrediction();
}

void Ball::SetRotation(radian x, radian y, radian z,
                       float bias) {  // radians per second for each axis
  Quaternion rotX;
  rotX.SetAngleAxis(clamp(x * 0.001f, -pi * 0.49f, pi * 0.49f), Vector3(-1, 0, 0));
  Quaternion rotY;
  rotY.SetAngleAxis(clamp(y * 0.001f, -pi * 0.49f, pi * 0.49f), Vector3(0, 1, 0));
  Quaternion rotZ;
  rotZ.SetAngleAxis(clamp(z * 0.001f, -pi * 0.49f, pi * 0.49f), Vector3(0, 0, 1));

  Quaternion tmpRotation_ms = rotX * rotY * rotZ;
  rotation_ms = rotation_ms.GetSlerped(bias, tmpRotation_ms);

  CalculatePrediction();
}

void Ball::SetRotation(const Vector3& rot, float bias) {  // radians per second for each axis
  SetRotation(rot.coords[0], rot.coords[1], rot.coords[2], bias);
}

void Ball::SetKnuckleShot(float intensity, float seed) {
  knuckleIntensity = clamp(intensity, 0.0f, 1.0f);
  knuckleSeed = seed;
  CalculatePrediction();
}

BallSpatialInfo Ball::CalculatePrediction() {
  Vector3 newMomentum;
  Quaternion newRotation_ms;

  // fill predictions

  Vector3 nextPos = positionBuffer;
  Quaternion nextOrientation = orientationBuffer;
  Vector3 momentumPredict = momentum;
  Quaternion rotationPredict_ms = rotation_ms;

  predictions[0] = nextPos;

  bool woodwork_enabled = true;
  bool netting_enabled = true;
  bool groundRotationEffects_enabled = true;
  bool swerve_enabled = true;

  float timeStep = 0.01f;  // 0.001f; // seconds
  bool autoDegrade_timeStep = false;

  // printf("timestep: %i\n", int(timeStep * 1000.0f));
  bool firstTime = true;

  BallPhysicsConfig physicsConfig;
  physicsConfig.bounce = bounce;
  physicsConfig.linearBounce = linearBounce;
  physicsConfig.drag = drag;
  physicsConfig.friction = friction;
  physicsConfig.linearFriction = linearFriction;
  physicsConfig.gravity = gravity;
  physicsConfig.grassHeight = grassHeight;
  physicsConfig.wind = weatherWind;
  physicsConfig.wetness = weatherWetness;

  ballTouchesNet = false;

  for (unsigned int predictTime_ms = int(timeStep * 1000.0f);
       predictTime_ms < ballPredictionSize_ms; predictTime_ms += int(timeStep * 1000.0f)) {
    BallPhysicsState physicsState{nextPos, momentumPredict};
    BallGroundInteraction groundInteraction =
        ApplyBallMotionForces(physicsState, physicsConfig, timeStep);
    nextPos = physicsState.position;
    momentumPredict = physicsState.momentum;

    float frictionFactor = groundInteraction.frictionFactor;
    float grassInfluenceBias = groundInteraction.grassInfluenceBias;

    float netAbsorbInv = 0.95f;
    float powFactor = 2.6f;
    float powerFac = 1.8f;  // lol varnames
    float postAbsorbInv = 0.8f;
    float ballRadius = physicsConfig.ballRadius;
    float postRadius = 0.07f;

    netAbsorbInv = std::pow(netAbsorbInv, timeStep * 100.0f);

    // woodwork

    if (firstTime && woodwork_enabled) {
      bool woodwork = false;

      // posts

      if (nextPos.coords[2] < goalHeight + ballRadius + postRadius &&
          (nextPos.Get2D().GetAbsolute() - Vector3(pitchHalfW, goalHalfWidth, 0)).GetLength() <
              ballRadius + postRadius) {
        Vector3 normal;

        if (nextPos.coords[0] < 0) {
          // left side of pitch
          if (nextPos.coords[1] < 0) {
            // 'lower' side of pitch
            normal = (nextPos.Get2D() - Vector3(-pitchHalfW, -goalHalfWidth, 0))
                         .GetNormalized(Vector3(1, 0, 0));
            float nextPosZ = nextPos.coords[2];
            nextPos = Vector3(-pitchHalfW, -goalHalfWidth, 0) + normal * (postRadius + ballRadius);
            nextPos.coords[2] = nextPosZ;
            woodwork = true;

          } else {
            // 'upper' side of pitch
            normal = (nextPos.Get2D() - Vector3(-pitchHalfW, goalHalfWidth, 0))
                         .GetNormalized(Vector3(1, 0, 0));
            float nextPosZ = nextPos.coords[2];
            nextPos = Vector3(-pitchHalfW, goalHalfWidth, 0) + normal * (postRadius + ballRadius);
            nextPos.coords[2] = nextPosZ;
            woodwork = true;
          }
        } else {
          // right side of pitch
          if (nextPos.coords[1] < 0) {
            // 'lower' side of pitch
            normal = (nextPos.Get2D() - Vector3(pitchHalfW, -goalHalfWidth, 0))
                         .GetNormalized(Vector3(-1, 0, 0));
            float nextPosZ = nextPos.coords[2];
            nextPos = Vector3(pitchHalfW, -goalHalfWidth, 0) + normal * (postRadius + ballRadius);
            nextPos.coords[2] = nextPosZ;
            woodwork = true;

          } else {
            // 'upper' side of pitch
            normal = (nextPos.Get2D() - Vector3(pitchHalfW, goalHalfWidth, 0))
                         .GetNormalized(Vector3(-1, 0, 0));
            // match->SetDebugPilon(Vector3(55, 3.8, 0) + normal * 5);
            float nextPosZ = nextPos.coords[2];
            nextPos = Vector3(pitchHalfW, goalHalfWidth, 0) + normal * (postRadius + ballRadius);
            nextPos.coords[2] = nextPosZ;
            woodwork = true;
          }
        }

        momentumPredict =
            (momentumPredict.Get2D().GetNormalized(normal) + (normal * 1.1f)).GetNormalized() *
                momentumPredict.Get2D().GetLength() * postAbsorbInv +
            (Vector3(0, 0, 1) * momentumPredict.coords[2]);
      }

      // crossbar

      Vector3 nextPosXZ = nextPos * Vector3(1, 0, 1);
      if ((nextPosXZ.GetAbsolute() - Vector3(pitchHalfW, 0, goalHeight)).GetLength() <
              ballRadius + postRadius &&
          fabs(nextPos.coords[1]) < goalHalfWidth + ballRadius + postRadius) {
        Vector3 normal;

        if (nextPos.coords[0] < 0) {
          // left side of pitch
          normal =
              (nextPosXZ - Vector3(-pitchHalfW, 0, goalHeight)).GetNormalized(Vector3(0, 0, 1));
          float nextPosY = nextPos.coords[1];
          nextPos = Vector3(-pitchHalfW, 0, goalHeight) + normal * (postRadius + ballRadius);
          nextPos.coords[1] = nextPosY;
          woodwork = true;

        } else {
          // right side of pitch
          normal =
              (nextPosXZ - Vector3(pitchHalfW, 0, goalHeight)).GetNormalized(Vector3(0, 0, -1));
          float nextPosY = nextPos.coords[1];
          nextPos = Vector3(pitchHalfW, 0, goalHeight) + normal * (postRadius + ballRadius);
          nextPos.coords[1] = nextPosY;
          woodwork = true;
        }

        Vector3 momentumPredictXZ = momentumPredict * Vector3(1, 0, 1);
        momentumPredict =
            (momentumPredictXZ.GetNormalized(normal) + (normal * 1.1f)).GetNormalized() *
                momentumPredictXZ.GetLength() * postAbsorbInv +
            (Vector3(0, 1, 0) * momentumPredict.coords[1]);
      }

      if (woodwork) {
        goalpostsound->SetPosition(nextPos);
        goalpostsound->SetGain(clamp(momentumPredict.GetLength() * 0.05f, 0.01f, 1.0f) * 0.5f *
                               GetConfiguration()->GetReal("audio_volume", 0.5f));
        goalpostsound->Poke(e_SystemType_Audio);
        match->AddExcitementBoost(0.85f, 3000);
        match->TriggerCommentary(CommentaryEvent::Post);

        const float rumbleIntensity = clamp(momentumPredict.GetLength() * 0.05f, 0.2f, 1.0f);
        match->RumblePlayingPads(rumbleIntensity, rumbleIntensity, 250);
        match->TriggerCameraShake(clamp(rumbleIntensity * 0.52f, 0.18f, 0.48f), 320);
        if (rumbleIntensity > 0.45f) {
          match->TriggerImpactFreeze(45);
        }
      }
    }

    // netting

    if (predictTime_ms <= 10 && netting_enabled) {
      const bool ballIsInGoal = match->IsBallInGoal();
      const bool goalScored = match->IsGoalScored();
      const signed int inGoal = ballIsInGoal ? 1 : -1;

      const bool behindBackline = fabs(nextPos.coords[0]) > pitchHalfW + 0.11f;
      const bool pastRearNet = fabs(nextPos.coords[0]) > pitchHalfW + goalDepth - 0.11f;
      const bool pastSideNet = fabs(nextPos.coords[1]) > goalHalfWidth - 0.11f;
      const bool pastTopNet = nextPos.coords[2] > goalHeight - 0.11f;

      // Side netting: absorb outward Y momentum and cradle ball softly inside goal
      if (ballIsInGoal && pastSideNet && behindBackline) {
        const float signY = static_cast<float>(signSide(nextPos.coords[1]));
        const float maxSideY = goalHalfWidth + 0.14f;
        if (fabs(nextPos.coords[1]) > maxSideY) {
          nextPos.coords[1] = signY * maxSideY;
        }
        if (momentumPredict.coords[1] * signY > 0.0f) {
          const float reboundY =
              std::min<float>(1.25f, static_cast<float>(std::fabs(momentumPredict.coords[1])) * 0.14f);
          momentumPredict.coords[1] = -signY * reboundY;
          momentumPredict.coords[0] *= 0.56f;
          momentumPredict.coords[2] *= 0.52f;
        } else {
          momentumPredict *= 0.88f;
        }
        if (predictTime_ms == 10)
          ballTouchesNet = true;
      }

      // Rear netting: cloth bulge + ~88% absorption so fast shots settle inside the net
      if (ballIsInGoal && pastRearNet && behindBackline) {
        const float signX = static_cast<float>(signSide(nextPos.coords[0]));
        const float maxRearX = pitchHalfW + goalDepth + 0.28f;
        if (fabs(nextPos.coords[0]) > maxRearX) {
          nextPos.coords[0] = signX * maxRearX;
        }
        if (momentumPredict.coords[0] * signX > 0.0f) {
          const float reboundX =
              std::min<float>(1.45f, static_cast<float>(std::fabs(momentumPredict.coords[0])) * 0.11f);
          momentumPredict.coords[0] = -signX * reboundX;
          momentumPredict.coords[1] *= 0.50f;
          momentumPredict.coords[2] *= 0.42f;
        } else {
          momentumPredict.coords[0] *= 0.85f;
          momentumPredict.coords[1] *= 0.88f;
        }
        if (predictTime_ms == 10)
          ballTouchesNet = true;
      }

      // Top netting: catch high shots hitting the roof of the net and drop downward
      if (ballIsInGoal && pastTopNet && behindBackline) {
        const float maxTopZ = goalHeight + 0.12f;
        if (nextPos.coords[2] > maxTopZ) {
          nextPos.coords[2] = maxTopZ;
        }
        if (momentumPredict.coords[2] > 0.0f) {
          momentumPredict.coords[2] = -std::min(1.40f, momentumPredict.coords[2] * 0.16f);
          momentumPredict.coords[0] *= 0.56f;
          momentumPredict.coords[1] *= 0.56f;
        }
        if (predictTime_ms == 10)
          ballTouchesNet = true;
      }

      // Prevent a scored ball from rolling back out across the goal line onto the pitch
      if (ballIsInGoal && behindBackline) {
        const float signX = static_cast<float>(signSide(nextPos.coords[0]));
        if (momentumPredict.coords[0] * signX < 0.0f &&
            fabs(nextPos.coords[0]) < pitchHalfW + 0.85f) {
          momentumPredict.coords[0] *= 0.80f;
        }
        if (goalScored && fabs(nextPos.coords[0]) < pitchHalfW + 0.24f) {
          nextPos.coords[0] = signX * (pitchHalfW + 0.24f);
          if (momentumPredict.coords[0] * signX < 0.0f) {
            momentumPredict.coords[0] = 0.0f;
          }
        }
      } else if (!ballIsInGoal && behindBackline && !pastRearNet && !pastSideNet && !pastTopNet) {
        (void)inGoal;
      }

      if (predictTime_ms == 10) {
        if (ballTouchesNet && !wasTouchingNet && netSwishSound) {
          netSwishSound->SetPosition(nextPos);
          netSwishSound->SetGain(clamp(momentumPredict.GetLength() * 0.06f, 0.08f, 0.85f) *
                                 GetConfiguration()->GetReal("audio_volume", 0.5f));
          netSwishSound->Poke(e_SystemType_Audio);
          match->RumblePlayingPads(0.35f, 0.25f, 160);
        }
        wasTouchingNet = ballTouchesNet;
      }

    }  // </goal collisions>

    // calculate rotation

    if (nextPos.coords[2] < 0.11f + grassHeight && groundRotationEffects_enabled) {
      // rewrite idea: find out difference in ball velo / roll velo and then change both ball velo
      // and rot (instead of having these 2 seperate sections)

      // ground friction induced rotation
      radian xR, yR;

      // x movement causes roll over y axis.. so this is correct ;)
      float radius = 0.11f;
      xR = momentumPredict.coords[1] / radius;
      yR = momentumPredict.coords[0] / radius;

      // clamp, because we can not rotate faster than this or the maths don't know what direction to
      // rotate into anymore
      Quaternion rotX;
      rotX.SetAngleAxis(clamp(xR * 0.001f, -pi * 0.49f, pi * 0.49f), Vector3(-1, 0, 0));
      Quaternion rotY;
      rotY.SetAngleAxis(clamp(yR * 0.001f, -pi * 0.49f, pi * 0.49f), Vector3(0, 1, 0));

      Quaternion groundRot = rotX * rotY;

      Quaternion oldToNewRotation = rotationPredict_ms.GetRotationTo(groundRot).GetNormalized();
      radian rotationChangePerSecond =
          fabs(oldToNewRotation.GetRotationAngle(QUATERNION_IDENTITY)) * 1000.0f;

      radian maxRotationChangePerSecond = 1.0f * pi * grassInfluenceBias;
      // ball slams into ground; see origin of frictionFactor variable for more clarity. this
      // happens only once per bounce this works here because the 'if' statement is always true when
      // frictionFactor > 0, because when then happens, nextPos.coords[2] has been set to ballRadius
      // anyway
      if (frictionFactor > 0.0f) {
        maxRotationChangePerSecond += 4.0f * pi;
      }
      volatile radian factor = 1.0f;
      if (rotationChangePerSecond > maxRotationChangePerSecond) {
        factor = maxRotationChangePerSecond / rotationChangePerSecond;
      }
      if (factor < 1.0f) {
        oldToNewRotation = oldToNewRotation.GetRotationMultipliedBy(factor);
      }

      Quaternion newRotationPredict_ms = oldToNewRotation * rotationPredict_ms;

      // rotation induced ground friction

      radian x, y, z;
      rotationPredict_ms.GetAngles(x, y, z);
      x = -x;

      // how fast the ball would move if we took 100% of its rotational velo
      Vector3 ballRotationMomentum;
      ballRotationMomentum.coords[0] = y * radius * 1000.0f;  // * bias;
      ballRotationMomentum.coords[1] = x * radius * 1000.0f;  // * bias;

      // mix (not sure if mathematically correct, i think so, but maybe check out on a rainy sunday
      // once)
      float rotBias =
          0.01f;  // lower == ball is lighter. higher == pitch/ball contact seems more 'rubbery'
      rotBias *= grassInfluenceBias;

      // ball slams into ground; see origin of frictionFactor variable for more clarity. this
      // happens only once per bounce this works here because the 'if' statement is always true when
      // frictionFactor > 0, because when then happens, nextPos.coords[2] has been set to ballRadius
      // anyway
      if (frictionFactor > 0.0f) {
        rotBias += 0.5f * frictionFactor;
      }
      rotBias = clamp(rotBias, 0.0f, 1.0f);
      momentumPredict.coords[0] =
          momentumPredict.coords[0] * (1.0f - rotBias) + ballRotationMomentum.coords[0] * rotBias;
      momentumPredict.coords[1] =
          momentumPredict.coords[1] * (1.0f - rotBias) + ballRotationMomentum.coords[1] * rotBias;

      // finally, add the previously calculated ground friction induced rotation
      rotationPredict_ms = newRotationPredict_ms;
    }

    // magnus effect (swerve)

    if (swerve_enabled) {
      Vector3 rotVec;
      rotationPredict_ms.GetAngles(rotVec.coords[0], rotVec.coords[1], rotVec.coords[2]);
      rotVec *= 10.0f;

      // magnus effect has a strength curve that goes down after a certain velocity
      float swerveAmount = NormalizedClamp(momentumPredict.GetLength(), 0.0f, 70.0f);
      // http://www.wolframalpha.com/input/?i=sin%28x+*+pi+*+0.7%29+^+2.2+from+x+%3D+0+to+1
      // <bazkie_drunk> ^ tnx, past myself, that's very convenient!
      swerveAmount = pow(std::sin(swerveAmount * pi * 0.94f), 2.6f);
      Vector3 adaptedMomentumPredict = momentumPredict.GetNormalized(0) * swerveAmount * 30.0f;

      Vector3 swerve = adaptedMomentumPredict.GetCrossProduct(-rotVec) * 1.0;

      momentumPredict += swerve * timeStep;
    }

    // S13 Knuckle Shot aerodynamic wobble & late dip when airborne with low spin
    if (knuckleIntensity > 0.01f && nextPos.coords[2] > ballRadius + grassHeight &&
        momentumPredict.GetLength() > 14.0f) {
      const Vector3 dir2D = momentumPredict.Get2D().GetNormalized(Vector3(1, 0, 0));
      const Vector3 lateral(-dir2D.coords[1], dir2D.coords[0], 0.0f);
      const float flightT = predictTime_ms * 0.001f;
      const float wobble = std::sin(flightT * 11.5f + knuckleSeed);
      const float dip = -0.35f + 0.55f * std::cos(flightT * 15.0f + knuckleSeed * 1.3f);
      const float amp = knuckleIntensity * NormalizedClamp(momentumPredict.GetLength(), 14.0f, 38.0f) * 9.5f;
      momentumPredict += (lateral * wobble + Vector3(0.0f, 0.0f, dip)) * (amp * timeStep);
    }

    // predict next ms

    nextPos += momentumPredict * timeStep;

    Vector3 rotationVector;
    rotationPredict_ms.GetAngles(rotationVector.coords[0], rotationVector.coords[1],
                                 rotationVector.coords[2]);
    rotationVector *= timeStep / 0.001f;
    Quaternion rotationPredictTimeStepped;
    rotationPredictTimeStepped.SetAngles(rotationVector.coords[0], rotationVector.coords[1],
                                         rotationVector.coords[2]);

    nextOrientation = rotationPredictTimeStepped * nextOrientation;

    if (predictTime_ms % 10 == 0) {
      if (autoDegrade_timeStep) {
        if (predictTime_ms == 100)
          timeStep = 0.005f;
        if (predictTime_ms == 200)
          timeStep = 0.01f;
        // if (predictTime_ms == 2000) timeStep = 0.04f; can't go above 0.01f, would leave open
        // spaces in array
      }

      predictions[predictTime_ms / 10] = nextPos;
    }

    if (predictTime_ms == 10) {
      newMomentum = momentumPredict;
      newRotation_ms = rotationPredict_ms;
      orientPrediction = nextOrientation;
    }

    firstTime = false;
  }

  return BallSpatialInfo(newMomentum, newRotation_ms);
}

Vector3 Ball::GetAveragePosition(unsigned int duration_ms) const {
  std::list<Vector3>::const_reverse_iterator iter = ballPosHistory.rbegin();
  unsigned int total = 0;
  Vector3 averageVec;
  while (iter != ballPosHistory.rend()) {
    averageVec += *iter;
    total++;
    if (total * 10 > duration_ms)
      break;
    iter++;
  }
  if (total > 0)
    averageVec /= total;
  else
    averageVec = Predict(0);
  return averageVec;
}

void Ball::TriggerBallTouchSound(float gain) {
  float finalGain = gain * 0.6f * GetConfiguration()->GetReal("audio_volume", 0.5f);
  if (finalGain > 0.01f) {
    sound->SetPosition(positionBuffer);
    sound->SetPitch(0.9f + random(0.0f, 0.2f));
    sound->SetGain(finalGain);
    sound->Poke(e_SystemType_Audio);
    if (gain >= 0.72f && kickPowerSound) {
      kickPowerSound->SetPosition(positionBuffer);
      kickPowerSound->SetPitch(0.94f + random(0.0f, 0.12f));
      kickPowerSound->SetGain(finalGain * 0.85f);
      kickPowerSound->Poke(e_SystemType_Audio);
      if (match) {
        match->RumblePlayingPads(0.28f * gain, 0.45f * gain, 95);
      }
    }
  }
}

void Ball::Process() {
  if (!IsReleaseVersion() && UserEventManager::GetInstance().GetKeyboardState(SDLK_BACKSPACE)) {
    Player* player = match->GetTeam(0)->GetDesignatedTeamPossessionPlayer();
    positionBuffer.Set(player->GetPosition() + player->GetDirectionVec() * 0.25f +
                       player->GetMovement() * 0.06f + Vector3(0, 0, 0.2f));
    SetMomentum(player->GetMovement() * 1.2f);
    SetRotation(0, 0, 0);
  }

  BallSpatialInfo spatialInfo = CalculatePrediction();
  momentum = spatialInfo.momentum;
  rotation_ms = spatialInfo.rotation_ms;

  positionBuffer = Predict(10);
  orientationBuffer = orientPrediction;

  ballPosHistory.push_back(positionBuffer);
  if (ballPosHistory.size() > ballHistorySize_ms)
    ballPosHistory.pop_front();

  Vector3 changedMomentum = momentum - previousMomentum;

  previousMomentum = momentum;
  previousPosition = positionBuffer;
}

void Ball::ApplyOnlineState(const Vector3& targetPos, const Vector3& targetVel,
                            bool isNewSnapshot) {
  Vector3 safeTargetPos = targetPos;
  if (!std::isfinite(safeTargetPos.coords[0]) || !std::isfinite(safeTargetPos.coords[1]) ||
      !std::isfinite(safeTargetPos.coords[2])) {
    safeTargetPos = positionBuffer;
  }
  safeTargetPos.coords[0] = clamp(safeTargetPos.coords[0], -pitchHalfW - 8.0f, pitchHalfW + 8.0f);
  safeTargetPos.coords[1] = clamp(safeTargetPos.coords[1], -pitchHalfH - 8.0f, pitchHalfH + 8.0f);
  safeTargetPos.coords[2] = clamp(safeTargetPos.coords[2], 0.11f, 35.0f);

  Vector3 safeTargetVel = targetVel;
  if (!std::isfinite(safeTargetVel.coords[0]) || !std::isfinite(safeTargetVel.coords[1]) ||
      !std::isfinite(safeTargetVel.coords[2])) {
    safeTargetVel = momentum;
  }
  safeTargetVel.coords[0] = clamp(safeTargetVel.coords[0], -75.0f, 75.0f);
  safeTargetVel.coords[1] = clamp(safeTargetVel.coords[1], -75.0f, 75.0f);
  safeTargetVel.coords[2] = clamp(safeTargetVel.coords[2], -55.0f, 55.0f);

  const Vector3 prevVel = momentum;
  if (isNewSnapshot) {
    const float dist = (safeTargetPos - positionBuffer).GetLength();
    if (dist > 1.8f) {
      positionBuffer = safeTargetPos;
    } else {
      positionBuffer = positionBuffer * 0.40f + safeTargetPos * 0.60f;
    }
    momentum = safeTargetVel;
    const float velDelta = (safeTargetVel - prevVel).GetLength();
    if (velDelta > 7.5f) {
      TriggerBallTouchSound(clamp(velDelta / 22.0f, 0.25f, 1.0f));
    }
  } else {
    positionBuffer += momentum * 0.01f;
    if (positionBuffer.coords[2] > 0.11f) {
      momentum.coords[2] -= 9.81f * 0.01f;
    }
    if (positionBuffer.coords[2] < 0.11f) {
      positionBuffer.coords[2] = 0.11f;
      if (momentum.coords[2] < 0.0f) {
        momentum.coords[2] *= -0.55f;
      }
    }
    momentum.coords[0] *= 0.996f;
    momentum.coords[1] *= 0.996f;
  }

  const Vector3 vel2D = momentum.Get2D() * 0.01f;
  const float speed2D = vel2D.GetLength();
  if (speed2D > 0.001f) {
    const Vector3 rotAxis = Vector3(-vel2D.coords[1], vel2D.coords[0], 0.0f).GetNormalized();
    Quaternion dq;
    dq.SetAngleAxis(speed2D / 0.11f, rotAxis);
    orientationBuffer = (dq * orientationBuffer).GetNormalized();
  }

  Vector3 simPos = positionBuffer;
  Vector3 simVel = momentum;
  const unsigned int predCount = ballPredictionSize_ms / 10;
  for (unsigned int i = 0; i < predCount; ++i) {
    predictions[i] = simPos;
    simPos += simVel * 0.01f;
    if (simPos.coords[2] > 0.11f) {
      simVel.coords[2] -= 9.81f * 0.01f;
    }
    if (simPos.coords[2] < 0.11f) {
      simPos.coords[2] = 0.11f;
      if (simVel.coords[2] < 0.0f) {
        simVel.coords[2] *= -0.55f;
      }
    }
    simVel.coords[0] *= 0.996f;
    simVel.coords[1] *= 0.996f;
  }
  orientPrediction = orientationBuffer;
  rotation_ms = QUATERNION_IDENTITY;

  ballPosHistory.push_back(positionBuffer);
  if (ballPosHistory.size() > ballHistorySize_ms) {
    ballPosHistory.pop_front();
  }
  previousMomentum = momentum;
  previousPosition = positionBuffer;
}

void Ball::PreparePutBuffers(unsigned long snapshotTime_ms) {
  buf_positionBuffer.SetValue(positionBuffer, snapshotTime_ms);  // Predict(0);//positionBuffer;
  buf_orientationBuffer.SetValue(orientationBuffer, snapshotTime_ms);
}

void Ball::FetchPutBuffers(unsigned long putTime_ms) {
  fetchedbuf_positionBuffer = buf_positionBuffer.GetValue(putTime_ms);
  fetchedbuf_orientationBuffer = buf_orientationBuffer.GetValue(putTime_ms);
}

void Ball::Put() {
  ball->SetPosition(fetchedbuf_positionBuffer, false);
  ball->SetRotation(fetchedbuf_orientationBuffer, false);
}

void Ball::ResetSituation(const Vector3& focusPos) {
  momentum = Vector3(0);
  rotation_ms = QUATERNION_IDENTITY;
  for (unsigned int i = 0; i < ballPredictionSize_ms / 10; i++) {
    predictions[i] = Vector3(focusPos + Vector3(0, 0, 0.11));
  }
  orientPrediction = QUATERNION_IDENTITY;
  ballPosHistory.clear();
  previousMomentum = Vector3(0);
  previousPosition = Vector3(focusPos + Vector3(0, 0, 0.11));
  positionBuffer = Vector3(focusPos + Vector3(0, 0, 0.11));
  orientationBuffer = QUATERNION_IDENTITY;
  ballTouchesNet = false;
}
