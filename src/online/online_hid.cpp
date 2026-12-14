#include "online_hid.hpp"

namespace online {

NetworkHIDevice::NetworkHIDevice() {
  deviceType = e_HIDeviceType_Gamepad;
  identifier = "online_remote";
  displayName = "Online Rakip";
  ResetInput();
}

void NetworkHIDevice::ResetInput() {
  std::lock_guard<std::mutex> lock(mutex);
  targetDirection_ = Vector3(0, 0, 0);
  activeDirection_ = Vector3(0, 0, 0);
  stagedButtons_.fill(false);
  currentButtons_.fill(false);
  previousButtons_.fill(false);
}

void NetworkHIDevice::ApplyRemoteInput(const OnlineInputPacket& pkt) {
  std::lock_guard<std::mutex> lock(mutex);
  targetDirection_ = Vector3(pkt.dirX, pkt.dirY, 0.0f);
  for (int i = 0; i < e_ButtonFunction_Size; ++i) {
    stagedButtons_[i] = (pkt.buttonMask & (1u << i)) != 0u;
  }
}

void NetworkHIDevice::Process() {
  std::lock_guard<std::mutex> lock(mutex);
  previousButtons_ = currentButtons_;
  currentButtons_ = stagedButtons_;
  activeDirection_ = targetDirection_;
}

bool NetworkHIDevice::GetButton(e_ButtonFunction buttonFunction) {
  std::lock_guard<std::mutex> lock(mutex);
  if (buttonFunction < 0 || buttonFunction >= e_ButtonFunction_Size)
    return false;
  return currentButtons_[buttonFunction];
}

float NetworkHIDevice::GetButtonValue(e_ButtonFunction buttonFunction) {
  return GetButton(buttonFunction) ? 1.0f : 0.0f;
}

void NetworkHIDevice::SetButton(e_ButtonFunction buttonFunction, bool state) {
  std::lock_guard<std::mutex> lock(mutex);
  if (buttonFunction >= 0 && buttonFunction < e_ButtonFunction_Size) {
    stagedButtons_[buttonFunction] = state;
  }
}

bool NetworkHIDevice::GetPreviousButtonState(e_ButtonFunction buttonFunction) {
  std::lock_guard<std::mutex> lock(mutex);
  if (buttonFunction < 0 || buttonFunction >= e_ButtonFunction_Size)
    return false;
  return previousButtons_[buttonFunction];
}

Vector3 NetworkHIDevice::GetDirection() {
  std::lock_guard<std::mutex> lock(mutex);
  return activeDirection_;
}

}  // namespace online
