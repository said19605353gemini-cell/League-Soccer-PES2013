#include <gtest/gtest.h>

#include <cmath>
#include <vector>

#include "onthepitch/player/humanoid/humanoid_ik.hpp"

using namespace blunted;

TEST(HumanoidIKTest, FootGroundingClampsAnkleAboveTurfAndTransfersKneeLift) {
  std::vector<IKPoseJoint> pose(5);
  for (auto& j : pose) {
    j.orientation = Quaternion(0, 0, 0, 1);
  }
  HumanoidIKIndices idx;
  idx.neck = 0;
  idx.leftKnee = 1;
  idx.leftAnkle = 2;
  idx.rightKnee = 3;
  idx.rightAnkle = 4;

  pose[idx.leftKnee].position = Vector3(0.0f, -0.1f, 0.45f);
  pose[idx.leftAnkle].position = Vector3(0.0f, -0.1f, -0.05f);  // Sunk beneath turf!
  pose[idx.rightKnee].position = Vector3(0.0f, 0.1f, 0.45f);
  pose[idx.rightAnkle].position = Vector3(0.0f, 0.1f, 0.25f);  // Airborne foot unchanged

  ApplyFootGroundingIK(pose, idx, 0.0f);

  EXPECT_GE(pose[idx.leftAnkle].position.coords[2], 0.085f);
  EXPECT_GT(pose[idx.leftKnee].position.coords[2], 0.45f);
  EXPECT_FLOAT_EQ(pose[idx.rightAnkle].position.coords[2], 0.25f);
}

TEST(HumanoidIKTest, BallStrikeAndLookAtStayAnatomicallyBounded) {
  std::vector<IKPoseJoint> pose(5);
  for (auto& j : pose) {
    j.orientation = Quaternion(0, 0, 0, 1);
  }
  HumanoidIKIndices idx = BuildHumanoidIKIndices(
      {"neck", "left_knee", "left_ankle", "right_knee", "right_ankle"});
  EXPECT_EQ(idx.neck, 0);
  EXPECT_EQ(idx.rightAnkle, 4);

  pose[idx.neck].position = Vector3(0.0f, 0.0f, 1.55f);
  pose[idx.rightKnee].position = Vector3(0.2f, 0.0f, 0.48f);
  pose[idx.rightAnkle].position = Vector3(0.15f, 0.0f, 0.14f);

  const Vector3 relBall(0.65f, 0.12f, 0.11f);
  const float beforeX = pose[idx.rightAnkle].position.coords[0];
  ApplyBallStrikeIK(pose, idx, relBall, true, false, 0.5f);
  EXPECT_GT(pose[idx.rightAnkle].position.coords[0], beforeX);
  EXPECT_LE(pose[idx.rightAnkle].position.coords[0] - beforeX, 0.165f);

  ApplyHeadLookAtIK(pose, idx, Vector3(3.0f, 4.0f, 0.11f), Vector3(1, 0, 0), 0.4f);
  EXPECT_FALSE(std::isnan(pose[idx.neck].orientation.elements[0]));
  EXPECT_NEAR(pose[idx.neck].orientation.GetMagnitude(), 1.0f, 1e-3f);
}

TEST(HumanoidIKTest, CrossFadePoseInterpolatesMidpoint) {
  std::vector<IKPoseJoint> prev(1), cur(1);
  prev[0].position = Vector3(0.0f, 0.0f, 0.0f);
  prev[0].orientation = Quaternion(0, 0, 0, 1);
  cur[0].position = Vector3(2.0f, 0.0f, 0.0f);
  cur[0].orientation = Quaternion(0, 0, 0, 1);

  CrossFadePose(cur, prev, 0.5f);
  EXPECT_FLOAT_EQ(cur[0].position.coords[0], 1.0f);
}

