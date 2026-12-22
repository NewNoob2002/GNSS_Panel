#include "Charger.h"
#include "GpioPin.h"
#include <HAL.h>
#include "SystemState.h"
#include <delay.h>
#include <ots.h>

static constexpr GpioPin powerLed(POWER_LED_PIN);
static constexpr GpioPin chargerControl(CHARGER_CTRL_PIN);
static constexpr GpioPin watchdogFeed(WATCHDOG_FEED_PIN);

// 电池与充电监控：BQ40Z50 采样、充电控制、MCU 片内温度、看门狗。只在固件与主机测试中编译；
// 电源时序（含低电量关机）见 HAL_Power.cpp。

// 产品扩展点：默认无动作，X1 用于电量补偿。
__attribute__((weak)) void
HAL::Power_ProductUpdate() {}

__attribute__((weak)) uint16_t
HAL::Power_AdjustPercent(uint16_t actualPercent) {
    return actualPercent;
}

// 中断只置标志，换算与写状态在主循环完成；结果寄存器保持到下一次 OtsStart()。
static volatile bool ots_ready;

static void
ots_callback(void) {
    ots_ready = true;
}

void
HAL::Battery_Init() {
    OtsInitConfig(ots_callback);
}

void
HAL::Power_Update() {
    WatchDog_Feed();
    if (ots_ready) {
        ots_ready = false;
        State::Power().batteryInfo.fOtsTemp = OTS_CalculateTemp();
    }
    OtsStart();
    Power_ProductUpdate();
    Power_GetInfo(&State::Power());
}

void
HAL::Power_GetInfo(Power_Monitor_t* info) {
    if (info == nullptr) {
        return;
    }
    if (millis() - State::Power().BatteryLastHandleTime >= 3000) {
        State::Power().BatteryLastHandleTime = millis();
        if (!systemInfo.board.online_device.bq40z50) {
            powerLed.toggle();
        } else {
            Battery_Sample(info->batteryInfo);
        }
    }
    if (info->batteryInfo.sample_valid && millis() - info->batteryInfo.last_sample_ms > 10000U) {
        info->batteryInfo.sample_valid = false;
        info->batteryInfo.current_valid = false;
    }
    info->batteryInfo.ChargerDetect = chargerControl.read();
    Charger_Protect(info->batteryInfo);
    Charger_Get().update(info->batteryInfo);
}

void
HAL::WatchDog_Feed() {
    if (millis() - State::Power().WatchDogLastFeedTime >= WATCHDOG_FEED_TIME) {
        State::Power().WatchDogLastFeedTime = millis();
        watchdogFeed.toggle();
    }
}
