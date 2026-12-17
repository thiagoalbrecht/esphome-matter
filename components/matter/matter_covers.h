#pragma once

#include "esphome/core/defines.h"
#if defined(USE_MATTER) && defined(USE_COVER)

#include "esphome/components/cover/cover.h"
#include "matter_endpoints.h"

#include <app/clusters/window-covering-server/window-covering-delegate.h>

namespace esphome::matter {

class MatterCoverMapping
    : public MatterEndpointMappingBase,
      public chip::app::Clusters::WindowCovering::Delegate {
public:
  MatterCoverMapping(cover::Cover *cover, uint16_t endpoint_id)
      : MatterEndpointMappingBase(endpoint_id), cover_(cover) {}

  void initialize() override;
  CHIP_ERROR HandleMovement(
      chip::app::Clusters::WindowCovering::WindowCoveringType type) override;
  CHIP_ERROR HandleStopMotion() override;

protected:
  static esp_err_t
  handle_basic_movement_(const chip::app::ConcreteCommandPath &path,
                         chip::TLV::TLVReader &reader, void *context);
  void request_position_(float position);
  void push_state_to_matter_();

  cover::Cover *cover_;
  bool position_aware_{false};
  esp_matter::command::callback_t previous_open_callback_{nullptr};
  esp_matter::command::callback_t previous_close_callback_{nullptr};
};

} // namespace esphome::matter

#endif // USE_MATTER && USE_COVER
