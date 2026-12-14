#ifndef _HPP_ONLINE_HID
#define _HPP_ONLINE_HID

#include <array>

#include "../hid/ihidevice.hpp"
#include "online_types.hpp"

namespace online {

class NetworkHIDevice : public IHIDevice {
public:
  NetworkHIDevice();
  virtual ~NetworkHIDevice() = default;

  virtual void LoadConfig() override {}
  virtual void SaveConfig() override {}

  virtual void Process() override;

  virtual bool GetButton(e_ButtonFunction buttonFunction) override;
  virtual float GetButtonValue(e_ButtonFunction buttonFunction) override;
  virtual void SetButton(e_ButtonFunction buttonFunction, bool state) override;
  virtual bool GetPreviousButtonState(e_ButtonFunction buttonFunction) override;
  virtual Vector3 GetDirection() override;

  virtual void SetRumble(float low_frequency, float high_frequency,
                         unsigned int duration_ms) override {
    (void)low_frequency;
    (void)high_frequency;
    (void)duration_ms;
  }

  void ApplyRemoteInput(const OnlineInputPacket& pkt);
  void ResetInput();

private:
  Vector3 targetDirection_{0, 0, 0};
  Vector3 activeDirection_{0, 0, 0};
  std::array<bool, e_ButtonFunction_Size> stagedButtons_{};
  std::array<bool, e_ButtonFunction_Size> currentButtons_{};
  std::array<bool, e_ButtonFunction_Size> previousButtons_{};
};

}  // namespace online

#endif
