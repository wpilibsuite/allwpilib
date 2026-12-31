// Copyright (c) FIRST and other WPILib contributors.
// Open Source Software; you can modify and/or share it under the terms of
// the WPILib BSD license file in the root directory of this project.

#pragma once

#include <memory>

#include "PneumaticsBase.hpp"
#include "wpi/hal/Types.h"
#include "wpi/hardware/bus/CANPort.hpp"
#include "wpi/units/pressure.hpp"
#include "wpi/util/DenseMap.hpp"
#include "wpi/util/mutex.hpp"

namespace wpi {
/** Module class for controlling a REV Robotics Pneumatic Hub. */
class PneumaticHub : public PneumaticsBase {
 public:
  /**
   * Constructs a PneumaticHub with the default ID (1).
   *
   * @param busId The bus ID.
   */
  explicit PneumaticHub(CANPort busId);

  /**
   * Constructs a PneumaticHub.
   *
   * @param busId The bus ID.
   * @param module module number to construct
   */
  PneumaticHub(CANPort busId, int module);

  ~PneumaticHub() override = default;

  bool GetCompressor() const override;

  /**
   * Disables the compressor. The compressor will not turn on until
   * EnableCompressorDigital(), EnableCompressorAnalog(), or
   * EnableCompressorHybrid() are called.
   */
  void DisableCompressor() override;

  void EnableCompressorDigital() override;

  /**
   * Enables the compressor in analog mode. This mode uses an analog pressure
   * sensor connected to analog channel 0 to cycle the compressor. The
   * compressor will turn on when the pressure drops below {@code minPressure}
   * and will turn off when the pressure reaches {@code maxPressure}.
   *
   * @param minPressure The minimum pressure. The compressor will turn on when
   * the pressure drops below this value. Range 0 - 120 PSI.
   * @param maxPressure The maximum pressure. The compressor will turn off when
   * the pressure reaches this value. Range 0 - 120 PSI. Must be larger then
   * minPressure.
   */
  void EnableCompressorAnalog(
      wpi::units::pounds_per_square_inch_t minPressure,
      wpi::units::pounds_per_square_inch_t maxPressure) override;

  /**
   * Enables the compressor in hybrid mode. This mode uses both a digital
   * pressure switch and an analog pressure sensor connected to analog channel 0
   * to cycle the compressor.
   *
   * The compressor will turn on when \a both:
   *
   * - The digital pressure switch indicates the system is not full AND
   * - The analog pressure sensor indicates that the pressure in the system is
   * below the specified minimum pressure.
   *
   * The compressor will turn off when \a either:
   *
   * - The digital pressure switch is disconnected or indicates that the system
   * is full OR
   * - The pressure detected by the analog sensor is greater than the specified
   * maximum pressure.
   *
   * @param minPressure The minimum pressure. The compressor will turn on when
   * the pressure drops below this value and the pressure switch indicates that
   * the system is not full.  Range 0 - 120 PSI.
   * @param maxPressure The maximum pressure. The compressor will turn off when
   * the pressure reaches this value or the pressure switch is disconnected or
   * indicates that the system is full. Range 0 - 120 PSI. Must be larger then
   * minPressure.
   */
  void EnableCompressorHybrid(
      wpi::units::pounds_per_square_inch_t minPressure,
      wpi::units::pounds_per_square_inch_t maxPressure) override;

  CompressorConfigType GetCompressorConfigType() const override;

  bool GetPressureSwitch() const override;

  wpi::units::ampere_t GetCompressorCurrent() const override;

  void SetSolenoids(int mask, int values) override;

  int GetSolenoids() const override;

  CANPort GetBusId() const override { return m_busId; }

  int GetModuleNumber() const override;

  int GetSolenoidDisabledList() const override;

  void FireOneShot(int index) override;

  void SetOneShotDuration(int index, wpi::units::second_t duration) override;

  bool CheckSolenoidChannel(int channel) const override;

  int CheckAndReserveSolenoids(int mask) override;

  void UnreserveSolenoids(int mask) override;

  bool ReserveCompressor() override;

  void UnreserveCompressor() override;

  Solenoid MakeSolenoid(int channel) override;
  DoubleSolenoid MakeDoubleSolenoid(int forwardChannel,
                                    int reverseChannel) override;
  Compressor MakeCompressor() override;

  void ReportUsage(std::string_view device, std::string_view data) override;
  void ReportUsage(std::string_view device, int instanceNumber,
                   std::string_view data) override;

  /** Version and device data received from a REV PH. */
  struct Version {
    /** The firmware major version. */
    uint32_t FirmwareMajor;
    /** The firmware minor version. */
    uint32_t FirmwareMinor;
    /** The firmware fix version. */
    uint32_t FirmwareFix;
    /** The hardware minor version. */
    uint32_t HardwareMinor;
    /** The hardware major version. */
    uint32_t HardwareMajor;
    /** The device's unique ID. */
    uint32_t UniqueId;
  };

  /**
   * Returns the hardware and firmware versions of this device.
   *
   * @return The hardware and firmware versions.
   */
  Version GetVersion() const;

  /**
   * Faults for a REV PH. These faults are only active while the condition is
   * active.
   */
  struct Faults {
    /** Fault on channel 0. */
    uint32_t channel0Fault : 1;
    /** Fault on channel 1. */
    uint32_t channel1Fault : 1;
    /** Fault on channel 2. */
    uint32_t channel2Fault : 1;
    /** Fault on channel 3. */
    uint32_t channel3Fault : 1;
    /** Fault on channel 4. */
    uint32_t channel4Fault : 1;
    /** Fault on channel 5. */
    uint32_t channel5Fault : 1;
    /** Fault on channel 6. */
    uint32_t channel6Fault : 1;
    /** Fault on channel 7. */
    uint32_t channel7Fault : 1;
    /** Fault on channel 8. */
    uint32_t channel8Fault : 1;
    /** Fault on channel 9. */
    uint32_t channel9Fault : 1;
    /** Fault on channel 10. */
    uint32_t channel10Fault : 1;
    /** Fault on channel 11. */
    uint32_t channel11Fault : 1;
    /** Fault on channel 12. */
    uint32_t channel12Fault : 1;
    /** Fault on channel 13. */
    uint32_t channel13Fault : 1;
    /** Fault on channel 14. */
    uint32_t channel14Fault : 1;
    /** Fault on channel 15. */
    uint32_t channel15Fault : 1;
    /** An overcurrent event occurred on the compressor output. */
    uint32_t compressorOverCurrent : 1;
    /** The compressor output has an open circuit. */
    uint32_t compressorOpen : 1;
    /** An overcurrent event occurred on a solenoid output. */
    uint32_t solenoidOverCurrent : 1;
    /** The input voltage is below the minimum voltage. */
    uint32_t brownout : 1;
    /** A warning was raised by the device's CAN controller. */
    uint32_t canWarning : 1;
    /** The hardware on the device has malfunctioned. */
    uint32_t hardwareFault : 1;

    /**
     * Gets whether there is a fault at the specified channel.
     * @param channel Channel to check for faults.
     * @return True if a fault exists at the channel, otherwise false.
     * @throws A ChannelIndexOutOfRange error if the provided channel is outside
     * of the range supported by the hardware.
     */
    bool GetChannelFault(int channel) const;
  };

  /**
   * Returns the faults currently active on this device.
   *
   * @return The faults.
   */
  Faults GetFaults() const;

  /**
   * Sticky faults for a REV PH. These faults will remain active until they
   * are reset by the user.
   */
  struct StickyFaults {
    /** An overcurrent event occurred on the compressor output. */
    uint32_t compressorOverCurrent : 1;
    /** The compressor output has an open circuit. */
    uint32_t compressorOpen : 1;
    /** An overcurrent event occurred on a solenoid output. */
    uint32_t solenoidOverCurrent : 1;
    /** The input voltage is below the minimum voltage. */
    uint32_t brownout : 1;
    /** A warning was raised by the device's CAN controller. */
    uint32_t canWarning : 1;
    /** The device's CAN controller experienced a "Bus Off" event. */
    uint32_t canBusOff : 1;
    /** The hardware on the device has malfunctioned. */
    uint32_t hardwareFault : 1;
    /** The firmware on the device has malfunctioned. */
    uint32_t firmwareFault : 1;
    /** The device has rebooted. */
    uint32_t hasReset : 1;
  };

  /**
   * Returns the sticky faults currently active on this device.
   *
   * @return The sticky faults.
   */
  StickyFaults GetStickyFaults() const;

  /** Clears the sticky faults. */
  void ClearStickyFaults();

  /**
   * Returns the current input voltage for this device.
   *
   * @return The input voltage.
   */
  wpi::units::volt_t GetInputVoltage() const;

  /**
   * Returns the current voltage of the regulated 5v supply.
   *
   * @return The current voltage of the 5v supply.
   */
  wpi::units::volt_t Get5VRegulatedVoltage() const;

  /**
   * Returns the total current drawn by all solenoids.
   *
   * @return Total current drawn by all solenoids.
   */
  wpi::units::ampere_t GetSolenoidsTotalCurrent() const;

  /**
   * Returns the current voltage of the solenoid power supply.
   *
   * @return The current voltage of the solenoid power supply.
   */
  wpi::units::volt_t GetSolenoidsVoltage() const;

  /**
   * Returns the raw voltage of the specified analog input channel.
   *
   * @param channel The analog input channel to read voltage from.
   * @return The voltage of the specified analog input channel.
   */
  wpi::units::volt_t GetAnalogVoltage(int channel) const override;

  /**
   * Returns the pressure read by an analog pressure sensor on the specified
   * analog input channel.
   *
   * @param channel The analog input channel to read pressure from.
   * @return The pressure read by an analog pressure sensor on the specified
   * analog input channel.
   */
  wpi::units::pounds_per_square_inch_t GetPressure(int channel) const override;

 private:
  class DataStore;
  friend class DataStore;
  friend class PneumaticsBase;
  PneumaticHub(CANPort busId, HAL_REVPHHandle handle, int module);

  static std::shared_ptr<PneumaticsBase> GetForModule(CANPort busId,
                                                      int module);

  std::shared_ptr<DataStore> m_dataStore;
  HAL_REVPHHandle m_handle;
  CANPort m_busId;
  int m_module;

  static wpi::util::mutex m_handleLock;
  static std::unique_ptr<wpi::util::DenseMap<int, std::weak_ptr<DataStore>>[]>
      m_handleMaps;
  static std::weak_ptr<DataStore>& GetDataStore(CANPort busId, int module);
};
}  // namespace wpi
