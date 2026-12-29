# HAL XRP Client

This is an extension that provides a client version of the XRP protocol for transmitting robot hardware interface state to an XRP robot over Bluetooth LE.

The client reads simulated HAL outputs after each simulation periodic cycle and
writes incoming sensor data directly to HAL simulation. It does not require the
HALSim websocket providers. XRP motor and servo values use the SimDevices
created by the XRP vendor library; digital I/O, analog inputs, encoders, and the
onboard IMU use the corresponding HAL simulation data.

## Configuration

After the XRP finishes calibrating, leave the Driver Station disabled. Open
**XRP Bluetooth** in the simulator, click **Scan**, select your XRP, and click
**Connect**. Use **Identify** to flash the onboard LED. The **USER** button
is available to robot code on DIO 0.

Optionally enter up to eight printable ASCII characters in **Computer label**
and press Enter or click elsewhere. The simulator saves the label locally and
sends it on connection and when you edit it. Anyone nearby can read it while
connected, so choose a public label such as `Table 07`. Leave it blank to
share no label. The simulator never fills in your computer name automatically.

Click **Scan** to refresh the **Device** list. With compatible firmware, a
busy XRP shows **In use by Table 07** or **In use** and cannot be selected.
Your own connection shows **Connected here**. Older firmware or a missed
advertisement can leave the list without usage information.

Startup checks the saved XRP for a live advertisement. **Connect** in the
window or toolbar runs the same check on the selected XRP. Windows can miss
several broadcasts from a busy XRP, so it waits up to 12 seconds for the
first report. Linux and macOS wait up to four seconds. An idle report lets
the connection proceed immediately. Setting `HALSIMXRP_BT_ADDRESS` or
`HALSIMXRP_BLUETOOTH_ADDRESS` bypasses the startup check.

Windows can keep the radio link open briefly after **Disconnect**.
If the XRP reports that it is in use, the simulator shows the owner label
when available. During the first four seconds of the check, the simulator
automatically connects if the same XRP starts advertising as idle.
A cached entry or timeout cannot clear a confirmed busy
report. If the XRP stays busy, click **Connect** after release without
running a full **Scan**. **Disconnect** cancels the check.

After an L2CAP session ends, current firmware can briefly retain the radio
link for a direct reconnect. With no remaining owner or packet subscription
it stays silent until another session starts or the link closes. A saved
target scan can therefore wait for normal advertising to resume.

Selecting a different XRP in the **Device** dropdown disconnects the current
XRP or cancels a connection attempt. Click **Connect** to connect to the
newly selected XRP.

**Any nearby computer can connect to an available XRP, control it, or rename
it.** No Bluetooth pairing or encryption is required. To switch computers,
click **Disconnect** on the first computer, then connect from the second.

After each connection, leave the Driver Station disabled for at least one
cycle. The simulator holds controls disabled until it observes that cycle
and submits a disabled update through the ordered command slot. If the slot
is busy, it remembers the cycle and retries with disabled controls. Enabled
updates cannot pass that write. Subsequent periodic updates are best effort.
Reconnecting over the same radio link starts this check again.

The client also has environment variable configuration for headless use.

``HALSIMXRP_BT_ADDRESS``: The Bluetooth target to connect to. On Linux and Windows, this is the Bluetooth device address. On macOS, this can be the CoreBluetooth UUID or advertised XRP device name. No default.

``HALSIMXRP_BT_ADDRESS_TYPE``: The Bluetooth LE address type. Supported values are `public` and `random`. Defaults to `random`.

The firmware advertises a device name of the form `WPIXRP-AAAA-BBBB`, exposes a custom GATT packet service, and can accept LE L2CAP Credit-Based Mode connections. Each GATT write value, GATT notification value, or L2CAP SDU contains one XRP protocol packet.

GATT service UUID: `7d2ea28a-f7bd-485d-9d6a-2c3f0b214a3f`

GATT control characteristic UUID: `7d2ea28b-f7bd-485d-9d6a-2c3f0b214a3f`

GATT status characteristic UUID: `7d2ea28c-f7bd-485d-9d6a-2c3f0b214a3f`

The read-only SPSM characteristic has UUID `7d2ea28d-f7bd-485d-9d6a-2c3f0b214a3f`.

On Linux the simulator reads two little-endian bytes from this characteristic before each channel open. The default firmware still registers `0x0081` for existing clients. The simulator accepts any dynamic SPSM from `0x0080` through `0x00ff`, including even numbers. A missing characteristic on older firmware, an unusable value or a channel refusal on a live link selects packet GATT. The simulator never guesses a number. An ownership conflict, unresolved security error or invalidated service requires a fresh connection. See [wpinet's transport notes](../../wpinet/doc/bluetooth-le.adoc).

Windows and macOS use GATT Write Without Response and notifications. CoreBluetooth exposes L2CAP as a stream, which does not preserve the packet boundaries required by this protocol.

GATT connections must support at least 92 bytes per notification (ATT MTU 95). The client checks this before reporting a connection. Windows and macOS manage MTU negotiation. CoreBluetooth exposes the write limit as a proxy for notification capacity. Linux can discover and open the packet channel at the default ATT MTU and requests a larger MTU for GATT fallback.

Periodic control packets are best effort and are not retried when the transport is busy. macOS drops periodic updates when CoreBluetooth cannot accept a write. Windows permits one GATT write in flight. A one-shot rename or identify request is retained until the transport is ready (after outstanding writes complete on Windows); newer control packets are dropped while it is pending so they cannot make the command's sequence stale. The firmware replies to a rename with an ACK-only status packet that reports whether the name was saved. Identify acknowledgements accompany normal sensor status packets.

### Linux connection diagnostics

Set `WPI_BLUETOOTH_DEBUG=1` before starting the simulator to enable Bluetooth
client diagnostics on stderr. For example, prefix your normal launch command:

```sh
WPI_BLUETOOTH_DEBUG=1 ./your-simulator-command 2>&1 | tee /tmp/xrp-client.log
```

The Linux transport logs UTC timestamps, a client identifier, connection
generations, socket descriptors and CIDs, `connect()`/`SO_ERROR` results,
SPSM reads, fallback reasons and GATT discovery stages. A successful L2CAP
session retains the ATT socket for indications. Packet GATT logs the MTU
and the selected characteristic and notification descriptor handles.

Traffic diagnostics log the first transmit and receive packet on each socket,
then summarize counts at most once every five seconds while packets are flowing.
The first transmit/receive can also trigger a summary. Counts reset when a new
socket opens; `rx_age_ms=-1` means no status packet has arrived on that socket.
Sends count packets accepted by the local socket, not delivery acknowledgments.
No control or status payload contents are logged. Diagnostics are off by default.

For reconnect problems, capture this output alongside the device's USB Serial
log and a Bluetooth monitor capture:

```sh
sudo btmon -C 200 -P -T -w /tmp/xrp-reconnect.btsnoop 2>&1 | tee /tmp/xrp-reconnect.btmon.txt
```

Include a successful connection, the disconnect, and a failing reconnect before
resetting the device. The explicit width avoids a narrow-output formatting crash
in older btmon versions; BlueZ fixes the bounds check in
[commit dca0f10fd560](https://kernel.googlesource.com/pub/scm/bluetooth/bluez/+/dca0f10fd560f8095493021ca2ac20236fde026e).

If the kernel journal reports `Bluetooth: Unable to allocate ident: -28` and
btmon shows L2CAP signaling requests with identifier zero, check for the Linux
kernel identifier leak fixed by
[commit 6e1930ece855](https://github.com/torvalds/linux/commit/6e1930ece855a4c256f1c7e6632d634cfb9888b5).
On affected kernels, receiving status packets eventually exhausts signaling
identifiers and reconnects can time out despite replies from the device. These
are kernel signaling identifiers, separate from XRP packet sequence numbers.
Use a kernel containing the fix when evaluating L2CAP reconnect reliability.

A rapid reconnect can encounter the previous link during teardown. For
transient resets, aborted connections or `ENOSYS`, the discovery path backs
off for 100 ms and then 500 ms within the overall setup deadline. It restarts
discovery each time. Disconnecting or selecting another target cancels the
retry. If ATT is busy, release the other client before trying again.

An immediate Linux GATT `connect()` failure with `ENOMEM` can also occur when
Linux refuses a channel on an underlying connection marked for teardown. The
client waits 250 ms and retries this specific failure once; disconnecting or
starting another connection cancels the pending retry. A second failure is
reported normally. This is separate from GATT discovery or firmware allocation.

If btmon shows repeated classic `Inquiry` commands during an LE connection
attempt, check for other discovery clients. The XRP scanner requests LE-only
discovery. Classic inquiry can delay the controller's LE connection setup beyond
the client's connection timeout. KDE Connect 25.12.3 can leave an existing
scan alive after its Bluetooth backend reports disabled: its
[`disable()` implementation](https://github.com/KDE/kdeconnect-kde/blob/v25.12.3/core/backends/bluetooth/bluetoothlinkprovider.cpp#L80)
drops the discovery-agent pointer without stopping it. That version also
[checks `AsyncLinkProvider` at startup](https://github.com/KDE/kdeconnect-kde/blob/v25.12.3/core/daemon.cpp#L81),
while the CLI stores `BluetoothLinkProvider`. Repeating the disable command or
restarting alone may therefore leave scanning enabled. For this version, append
`AsyncLinkProvider` to the existing `[General] disabled_providers` list in
`~/.config/kdeconnect/config`, retaining `BluetoothLinkProvider` and other entries,
and restart KDE Connect. Verify discovery stays off beyond its 30-second scan
interval; do not rely only on the CLI's reported state. Remove both Bluetooth
entries and restart when intentionally re-enabling that backend. Check the
adapter's actual discovery state with:

```sh
busctl --system get-property org.bluez /org/bluez/hci0 org.bluez.Adapter1 Discovering
```

To identify other discovery clients, capture BlueZ adapter calls (requires
system-bus monitoring privileges) and match each `sender=:1.N` to
`busctl --system list`. Start the capture before triggering a fresh discovery
request: an existing session can keep scanning without any further D-Bus calls,
so a quiet trace alone does not establish that discovery has stopped.

```sh
sudo timeout 20s dbus-monitor --system "type='method_call',destination='org.bluez',interface='org.bluez.Adapter1'" > /tmp/xrp-discovery-dbus.log
busctl --system list --no-pager > /tmp/xrp-discovery-clients.txt
```

### macOS application permissions

Add `NSBluetoothAlwaysUsageDescription` to the `Info.plist` of the application
that loads HALSim XRP.

```xml
<key>NSBluetoothAlwaysUsageDescription</key>
<string>Connect to an XRP robot to run WPILib robot programs.</string>
```

HALSim XRP is a shared library. It cannot supply the host's usage description.
For Java, Python, or IDE launches, check which application runs the simulation
and verify its Bluetooth access in System Settings. macOS can terminate the
host if it accesses Bluetooth without a usage description.

## XRP Protocol

The WPILib XRP protocol is binary-based to save Bluetooth bandwidth. Each GATT write value, GATT notification value, or L2CAP SDU contains exactly one protocol packet with no additional length prefix.

All multi-byte values are big-endian. Each packet starts with the same 5-byte header:

| 2 bytes             | 1 byte            | 2 bytes                | n bytes   |
|---------------------|-------------------|------------------------|-----------|
| _uint16_t_ sequence | _uint8_t_ control | _uint16_t_ field mask  | payload   |

The payload contains each field selected by the field mask, emitted in ascending bit order. Packets with unknown field bits or payload sizes that do not exactly match the selected fields are ignored.

Sequences advance modulo 65536. Duplicate and stale packets are ignored; forward jumps must be smaller than 32768. Status packets may be coalesced by the firmware, including across rollover. A new connection resets the client's status sequence tracking.

### Control Byte

For WPILib -> XRP control packets, the control byte indicates the current `enabled` state of the WPILib robot code. When this is set to `1`, the robot is enabled, and when it is set to `0`, it is disabled.

For XRP -> WPILib status packets, the control byte is a copy of the most recent accepted WPILib -> XRP control byte.

### WPILib -> XRP Control Fields

| Bit   | Field       | Payload       |
|-------|-------------|---------------|
| 0     | XRPMotor 0  | _int16_t_ pwm |
| 1     | XRPMotor 1  | _int16_t_ pwm |
| 2     | XRPMotor 2  | _int16_t_ pwm |
| 3     | XRPMotor 3  | _int16_t_ pwm |
| 4     | XRPServo 4  | _uint8_t_ degrees |
| 5     | XRPServo 5  | _uint8_t_ degrees |
| 6     | XRPServo 6  | _uint8_t_ degrees |
| 7     | XRPServo 7  | _uint8_t_ degrees |
| 8     | DIO 0-7     | _uint8_t_ present mask, _uint8_t_ value mask |
| 9     | Computer label | _uint8_t_ length, followed by 0–8 printable ASCII bytes |
| 14    | Identify    | No payload; must be the only field |
| 15    | Device name | _uint8_t_ length, followed by `length` printable ASCII bytes |

The computer label uses only bit 9 (`0x0200`) and the shared sequence number.
Length zero clears the label. There is no ACK. The firmware ignores the
control byte and leaves the outputs, watchdog, and control timing echo alone.
Older firmware ignores the separate label packet.

While connected, supported XRPs advertise about once per second. The primary
advertisement contains 128-bit Service Data (AD type `0x21`) with the XRP
service UUID in Bluetooth byte order, version byte `1`, four board ID bytes
in display order, and the label bytes. The board ID supplies a default name
if the scanner misses the name in the scan response.

The XRP Bluetooth window's **Identify** button requests a five-second flash of
the connected XRP's onboard LED. It works while disabled and restores the latest
robot-program DIO 1 value afterward. The firmware owns the timer, so the flash
finishes even after disconnecting. Both the client and firmware must support
this command; the GUI reports when the request is not acknowledged.

Identify packets use only bit 14, no payload, and the shared control sequence.
The firmware ignores their `ctrl` byte and does not feed the watchdog, change
motor/servo outputs, or update the control timing echo. ACKs echo field mask
`0x4000`. Repeating the command restarts the five-second flash.

XRPMotor `pwm` values are clamped to `-255` to `255`, matching the XRP motor PWM magnitude plus direction. XRPServo `degrees` values are clamped to `0` to `180`, matching the integer degree value applied by the XRP servo library. DIO payload bits are channel-indexed; bit `n` in the present mask means DIO channel `n` is included, and bit `n` in the value mask is that channel's value.

A device name control packet must use only field bit 15. The payload may contain either the full `WPIXRP-` name or just the suffix. The firmware validates the name, writes it to `/config.ini`, and reboots so the new Bluetooth advertisement name is applied.

### XRP -> WPILib Status Fields

| Bit   | Field        | Payload |
|-------|--------------|---------|
| 0     | Encoder 0    | _int32_t_ count, _uint32_t_ period numerator |
| 1     | Encoder 1    | _int32_t_ count, _uint32_t_ period numerator |
| 2     | Encoder 2    | _int32_t_ count, _uint32_t_ period numerator |
| 3     | Encoder 3    | _int32_t_ count, _uint32_t_ period numerator |
| 4     | DIO 0-7      | _uint8_t_ present mask, _uint8_t_ value mask |
| 5     | XRPGyro      | _float_ rate_x, _float_ rate_y, _float_ rate_z, _float_ angle_x, _float_ angle_y, _float_ angle_z |
| 6     | XRPAccel     | _float_ accel_x, _float_ accel_y, _float_ accel_z |
| 7     | AnalogIn 0   | _uint16_t_ value |
| 8     | AnalogIn 1   | _uint16_t_ value |
| 9     | AnalogIn 2   | _uint16_t_ value |
| 10    | Input voltage | _uint16_t_ millivolts |
| 11    | Timing       | _uint16_t_ last control sequence, _uint16_t_ control receive age in 10 us units |
| 12    | Command ACK  | _uint16_t_ control sequence, _uint16_t_ control field mask, _uint8_t_ result |

The gyro and accelerometer status fields update `OnboardIMU` as well as the
Bluetooth GUI. Use `OnboardIMU` with the `FLAT` mount orientation to read
angles, angular rates, and acceleration.
Wire angles and rates are in degrees and degrees/second, and acceleration is
in g. `OnboardIMU` returns radians, radians/second, and meters/second squared,
respectively. Sensor axes retain the firmware convention, and the continuous
Z angle supplies yaw. Call `resetYaw()` / `ResetYaw()` / `reset_yaw()` to reset
the heading without changing the raw X/Y/Z angles.

XRP status currently reports DIO 0, the user button. Analog values are scaled over `0` to `5 V`, where `0` is `0 V` and `65535` is `5 V`. Command ACKs use bit 12; result `0` is success and result `1` is rejected. Rename ACKs are sent alone; identify ACKs are appended to normal sensor status.

#### Quadrature encoders

Encoder IDs map to XRP quadrature encoders as follows:

| ID | Description |
|----|-------------|
| 0  | Left Motor Encoder  |
| 1  | Right Motor Encoder |
| 2  | Motor 3 Encoder     |
| 3  | Motor 4 Encoder     |

Encoder period uses a fixed denominator of `1000000`. `period numerator >> 1` is the period in microseconds, and the low bit is the direction bit (`1` for forward, `0` for reverse). A period numerator of `0xffffffff` indicates no valid period.

#### Input Voltage

The input voltage field reports board VIN in millivolts. The client displays it
in volts as **Input voltage** in the **XRP Status** window, with the same age
indicator and drag-to-plot support as other sensor readings. It also updates
HAL's battery voltage, available to robot code through
`RobotController.getBatteryVoltage()` (Java) or
`frc::RobotController::GetBatteryVoltage()` (C++).

VIN is the supply after the XRP's power switch and can come from USB or the
battery. No robot-program analog input configuration is needed.

#### Timing

The timing field lets the client estimate application-level round-trip latency.

`last control sequence` echoes the most recent accepted WPILib -> XRP control packet sequence number. `control receive age in 10 us units * 10` is the time in microseconds between receiving that control packet and producing the status packet.

A control receive age of `0xffff` indicates no control packet has been accepted yet or the age exceeded the representable range.
