#include "Node.h"
#include "Def/DP_Power.h"
#include "Log.h"
#include "HAL/Def/HAL_Board.h"
#include <limits>
namespace {
class PowerNode final : public dp::ValueNode<dp::PowerState> {
public:
    explicit PowerNode(DataBroker* broker) : ValueNode(dp::names::Power, broker) {}
    bool init() override { startTimer(20); return isRegistered() && hasTimer(); }
    int onEvent(EventParam_t* event) override {
        if (!event) return RES_PARAM_ERROR;
        if (event->event == EVENT_TIMER) { refresh(); return RES_OK; }
        if (event->event != EVENT_NOTIFY) return ValueNode::onEvent(event);
        dp::PowerCommand command;
        const int decoded = DataProc::ReadPayload(event, command);
        if (decoded != RES_OK) return decoded;
        auto next = state_;
        auto* device = hal::manager().getDevice(hal::names::Power);
        switch (command.operation) {
        case dp::PowerOperation::AcknowledgeNavigation:
            if (command.navigation.standby) next.navigation.standby = false;
            if (command.navigation.shutdown) next.navigation.shutdown = false;
            if (command.navigation.power_on) next.navigation.power_on = false;
            commit(next);
            return RES_OK;
        case dp::PowerOperation::Prepare: {
            hal::BoardState board;
            if (next.pending || (command.action != hal::PowerCommand::Off && command.action != hal::PowerCommand::Reboot)
                || next.token == std::numeric_limits<uint64_t>::max()) return RES_PARAM_ERROR;
            if (command.action == hal::PowerCommand::Reboot
                && (hal::read(hal::manager().getDevice(hal::names::Board), board) != DeviceObject::RES_OK
                    || !board.capabilities.reboot_available)) return RES_PARAM_ERROR;
            ++next.token;
            next.action = command.action;
            next.pending = true;
            commit(next);
            return RES_OK;
        }
        case dp::PowerOperation::Cancel:
            if (command.token != next.token) return RES_PARAM_ERROR;
            next.pending = false;
            commit(next);
            return RES_OK;
        case dp::PowerOperation::RequestOn:
            if (next.platform.powered_on) return RES_OK;
            if (hal::ioctl(device, hal::kRequestPowerOn) != DeviceObject::RES_OK) return RES_OK;
            next.platform.powered_on = true;
            next.platform.standby = next.platform.shutting_down = false;
            commit(next);
            return RES_OK;
        case dp::PowerOperation::Execute:
            if (!command.token) return RES_PARAM_ERROR;
            if (command.token == executed_token_) return RES_OK;
            if (!next.pending || command.token != next.token || next.calls == std::numeric_limits<uint64_t>::max())
                return RES_PARAM_ERROR;
            next.pending = false;
            ++next.calls;
            executed_token_ = command.token;
            commit(next); // 副作用前消费 token，防止同步回调重入导致重复执行。
            if (hal::write(device, next.action) != DeviceObject::RES_OK) return RES_UNKNOWN;
            refresh();
            return RES_OK;
        default: return RES_PARAM_ERROR;
        }
    }
private:
    uint64_t executed_token_ = 0;
    /** @brief 所有电源写入统一记录上升沿，重复值及确认消费不会再次触发。 */
    void commit(dp::PowerState next) {
        if (!(next.platform == state_.platform)) {
            APP_LOG_I("Power", "on=%d standby=%d shutting_down=%d cause=%u", next.platform.powered_on,
                      next.platform.standby, next.platform.shutting_down, static_cast<unsigned>(next.platform.cause));
        }
        if (next.platform.standby && !state_.platform.standby) {
            next.navigation.standby = true;
            next.navigation.shutdown = next.navigation.power_on = false;
        }
        if (next.platform.shutting_down && !state_.platform.shutting_down)
            next.navigation.shutdown = true;
        if (next.platform.powered_on && !state_.platform.powered_on)
            next.navigation.power_on = true;
        ValueNode::commit(next);
    }
    void refresh() {
        hal::PowerState report;
        if (hal::read(hal::manager().getDevice(hal::names::Power), report) != DeviceObject::RES_OK) return;
        auto next = state_;
        if (report.powered_on && !last_.powered_on) {
            next.platform.powered_on = true;
            next.platform.standby = next.platform.shutting_down = false;
        }
        if (report.powered_on && report.shutting_down && !next.platform.standby) {
            next.platform.shutting_down = true;
            next.platform.cause = report.cause;
            next.pending = false;
        }
        if (report.powered_on && report.request_rejected && !report.shutting_down) {
            next.platform.shutting_down = false;
            next.navigation.shutdown = false;
        }
        if (report.standby) {
            next.platform.standby = true;
            next.platform.powered_on = next.platform.shutting_down = next.pending = false;
        }
        next.platform.request_pending = report.request_pending;
        next.platform.request_rejected = report.request_rejected;
        last_ = report;
        commit(next);
    }
    hal::PowerState last_{};
};
}
DP_CREATE(Power, PowerNode)
