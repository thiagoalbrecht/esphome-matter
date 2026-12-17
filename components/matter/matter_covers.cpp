#include "esphome/core/defines.h"
#if defined(USE_MATTER) && defined(USE_COVER)

#include "esphome/core/helpers.h"
#include "esphome/core/log.h"
#include "matter_component.h"
#include "matter_covers.h"

#include <app-common/zap-generated/attributes/Accessors.h>
#include <app/clusters/window-covering-server/window-covering-server.h>
#include <platform/CHIPDeviceLayer.h>

#include <cmath>
#include <vector>

namespace esphome::matter {

static const char *const TAG = "matter.cover";
namespace WC = chip::app::Clusters::WindowCovering;
using chip::Protocols::InteractionModel::Status;

namespace {

// Non-position-aware open/close commands do not call the SDK movement delegate.
// These mappings are registered under the Matter lock during initialization.
std::vector<MatterCoverMapping *> basic_cover_mappings;

} // namespace

void MatterComponent::register_cover(cover::Cover *cover,
                                     uint16_t endpoint_id) {
  this->mappings_.push_back(new MatterCoverMapping(cover, endpoint_id));
}

void MatterCoverMapping::initialize() {
  if (this->cover_ == nullptr)
    return;

  {
    esp_matter::lock::ScopedChipStackLock lock(portMAX_DELAY);
    if (!this->has_server_cluster(WC::Id))
      return;
    this->position_aware_ = WC::HasFeaturePaLift(this->endpoint_id());
    if (this->position_aware_ &&
        !this->cover_->get_traits().get_supports_position()) {
      ESP_LOGE(TAG, "Endpoint %u requires a cover with position support",
               this->endpoint_id());
      return;
    }

    this->SetEndpoint(this->endpoint_id());
    WC::SetDefaultDelegate(this->endpoint_id(), this);
    WC::ConfigStatusUpdateFeatures(this->endpoint_id());
    if (!this->position_aware_) {
      auto *cluster = esp_matter::cluster::get(this->endpoint_id(), WC::Id);
      auto *open = esp_matter::command::get(cluster, WC::Commands::UpOrOpen::Id,
                                            esp_matter::COMMAND_FLAG_ACCEPTED);
      auto *close =
          esp_matter::command::get(cluster, WC::Commands::DownOrClose::Id,
                                   esp_matter::COMMAND_FLAG_ACCEPTED);
      if (open == nullptr || close == nullptr) {
        ESP_LOGE(TAG, "Endpoint %u is missing open/close commands",
                 this->endpoint_id());
        return;
      }
      this->previous_open_callback_ =
          esp_matter::command::get_user_callback(open);
      this->previous_close_callback_ =
          esp_matter::command::get_user_callback(close);
      basic_cover_mappings.push_back(this);
      esp_matter::command::set_user_callback(open, handle_basic_movement_);
      esp_matter::command::set_user_callback(close, handle_basic_movement_);
    }
  }

  this->cover_->add_on_state_callback(
      [this]() { this->push_state_to_matter_(); });
  this->push_state_to_matter_();
}

CHIP_ERROR MatterCoverMapping::HandleMovement(WC::WindowCoveringType type) {
  if (type != WC::WindowCoveringType::Lift || !this->position_aware_)
    return CHIP_ERROR_NOT_IMPLEMENTED;

  esp_matter_attr_val_t target;
  if (esp_matter::attribute::get_val(
          this->endpoint_id(), WC::Id,
          WC::Attributes::TargetPositionLiftPercent100ths::Id,
          &target) != ESP_OK ||
      target.is_null())
    return CHIP_ERROR_INCORRECT_STATE;
  if (target.val.u16 > 10000)
    return CHIP_ERROR_INVALID_ARGUMENT;

  // Matter uses 0 for fully open. ESPHome uses 1 for fully open.
  this->request_position_(1.0f - target.val.u16 / 10000.0f);
  return CHIP_NO_ERROR;
}

CHIP_ERROR MatterCoverMapping::HandleStopMotion() {
  global_matter_component->defer_to_main_loop(
      [this]() { this->cover_->make_call().set_stop(true).perform(); });
  return CHIP_NO_ERROR;
}

esp_err_t MatterCoverMapping::handle_basic_movement_(
    const chip::app::ConcreteCommandPath &path, chip::TLV::TLVReader &reader,
    void *context) {
  for (auto *mapping : basic_cover_mappings) {
    if (mapping->endpoint_id() != path.mEndpointId)
      continue;

    bool open = path.mCommandId == WC::Commands::UpOrOpen::Id;
    auto previous = open ? mapping->previous_open_callback_
                         : mapping->previous_close_callback_;
    if (previous != nullptr) {
      chip::TLV::TLVReader previous_reader;
      previous_reader.Init(reader);
      esp_err_t err = previous(path, previous_reader, context);
      if (err != ESP_OK)
        return err;
    }

    // Both open/close commands have empty payloads. Validate before
    // dispatching.
    WC::Commands::UpOrOpen::DecodableType command;
    if (chip::app::DataModel::Decode(reader, command) == CHIP_NO_ERROR &&
        WC::GetMotionLockStatus(path.mEndpointId) == Status::Success)
      mapping->request_position_(open ? cover::COVER_OPEN
                                      : cover::COVER_CLOSED);
    return ESP_OK; // The SDK callback supplies the Matter response.
  }
  return ESP_OK;
}

void MatterCoverMapping::request_position_(float position) {
  global_matter_component->defer_to_main_loop([this, position]() {
    this->cover_->make_call().set_position(position).perform();
  });
}

void MatterCoverMapping::push_state_to_matter_() {
  float position = this->cover_->position;
  auto operation = this->cover_->current_operation;
  CHIP_ERROR err = chip::DeviceLayer::SystemLayer().ScheduleLambda(
      [this, position, operation]() {
        if (this->position_aware_) {
          WC::NPercent100ths reported_position;
          reported_position.SetNull();
          if (std::isfinite(position))
            reported_position.SetNonNull(static_cast<uint16_t>(
                std::lround((1.0f - clamp(position, 0.0f, 1.0f)) * 10000.0f)));
          if (operation == cover::COVER_OPERATION_IDLE)
            WC::Attributes::TargetPositionLiftPercent100ths::Set(
                this->endpoint_id(), reported_position);
          WC::LiftPositionSet(this->endpoint_id(), reported_position);
        }

        WC::OperationalState state = WC::OperationalState::Stall;
        if (operation == cover::COVER_OPERATION_OPENING)
          state = WC::OperationalState::MovingUpOrOpen;
        else if (operation == cover::COVER_OPERATION_CLOSING)
          state = WC::OperationalState::MovingDownOrClose;
        uint8_t raw = static_cast<uint8_t>(state);
        WC::OperationalStatusSet(
            this->endpoint_id(),
            chip::BitMask<WC::OperationalStatus>(raw | (raw << 2)));
      });
  if (err != CHIP_NO_ERROR)
    ESP_LOGE(TAG, "Cannot schedule state update for endpoint %u: %s",
             this->endpoint_id(), err.AsString());
}

} // namespace esphome::matter

#endif // USE_MATTER && USE_COVER
