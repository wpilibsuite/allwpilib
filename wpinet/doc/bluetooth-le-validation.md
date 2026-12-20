# BLE packet client validation on XRP Beta

The Linux client uses direct ATT for discovery and fallback, and a separate
LE credit-based channel for packet traffic when available. The
[transport notes](bluetooth-le.adoc) describe configuration and ownership.
This record covers a single bench setup and makes no qualification claim.

The [saved-target results](#saved-target-startup-and-idle-busy-advertising)
cover the installed firmware. The preceding
[rapid reconnect follow-up](#rapid-reconnect-follow-up) describes the
first retained-link implementation.

## Reproducing the measurements

The December 2026 bench used a dedicated USB-powered Beta with Driver Station
disabled, a public LE address, one Intel USB adapter (8087:0032), Linux
7.0.0-44-generic, BlueZ 5.85 and a 15 ms connection interval. The device
stayed in place. No other controller ran. Background scanning was stopped
for traffic measurements. Busy advertising was left at the firmware default.
The opt-in busy probe firmware was built separately and was not used on air.

* The original library came from allwpilib `142fa766a0`. The original board
  reported 3.0.0 BLE and lacked the SPSM characteristic. Its exact binary
  was unknown. The rollback was a Beta build from firmware `439f2667a8`.
* The standard candidate Beta UF2 has SHA-256
  `06cc57084cc12ac273b31bf9bfd528323a372fdaa7d7987e221929821970541b`.
  Only the experimental build set `XRP_TEST_LE_PSM=0x82`. Registration and
  the readable value use the same constant.
* Separate local C++ drivers used pinned shared libraries and monotonic
  timestamps. Library SHA-256 prefixes were `793160302fe5` for the original,
  `01f9a08e2519` for the tuned discovery run and `d9194770a9b7` for the
  subsequent review build. A separate driver used the actual HALSim
  extension, reset the simulated Driver Station and checked that it stayed
  disabled. A Python BlueZ probe independently resolved the service and read
  the number. Its timing was excluded from the C++ comparison.
* On a dedicated, disabled board, record the installed version and a rollback
  image before upgrading. Start a local btmon capture before connecting.
  Use the firmware probe's discovery-only mode and then the packet client.
  For each physical connection correlate ATT Read Request and Response
  (value handle 0x000d on this image), LE credit-based request and result,
  application CCCD writes (0x000b) and disconnect events. A reused HCI
  handle alone does not establish link continuity. Keep captures private.
* Submit a 19-byte disabled control at 50 Hz, big-endian sequence, zero
  control byte, mask 0x01ff and fourteen zero bytes. Use one sequence for
  controls and Identify. Record successful submissions, status sequence,
  echo and control age. Enable diagnostics for reconnect testing and disable
  them during steady traffic. Wait five seconds between spaced requests.
  Restart the process immediately for rapid requests.

## Compatibility and connection setup

Times are milliseconds from the request. Pairs give median / p95 among
successes. Each row is a separate cohort. Link starts count successful
physical connections observed within the window, including internal retries.
An already open link can serve several processes. The channels column counts
successful opens. GATT includes forced GATT where specified.

| Client and firmware | First status / attempts | Link starts | Fresh reads | Channels | GATT | Ready | First status |
|---|---:|---:|---:|---:|---:|---:|---:|
| Original, original spaced | 20/20 | 24 | 0 | 18 | 2 | 333 / 804 | 335 / 820 |
| Original, original rapid | 128/128 | 1 | 0 | 127 | 1 | 21 / 37 | 37 / 41 |
| New, original spaced | 20/20 | 20 | 0 | 0 | 20 | 581 / 674 | 591 / 677 |
| Original, standard, five forced GATT | 10/10 | 2 | 0 | 4 | 6 | 129 / 454 | 85 / 455 |
| BlueZ prototype, standard | 5/5 | 5 | 5 | 5 | 0 | 459 / 521 | 471 / 522 |
| New, standard spaced | 20/20 | 20 | 20 | 20 | 0 | 597 / 654 | 601 / 671 |
| New, standard rapid | 128/128 | 128 | 128 | 128 | 0 | 620 / 712 | 631 / 729 |
| New, alternate 0x0082 rapid | 5/5 | 5 | 5 | 5 | 0 | 637 / 729 | 655 / 746 |
| New, rollback rapid | 5/5 | 0 | 0 | 0 | 5 | 229 / 234 | 245 / 260 |
| New, restored standard rapid | 5/5 | 5 | 5 | 5 | 0 | 650 / 680 | 656 / 696 |

The original client also passed 10/10 smoke attempts on original firmware
(four L2CAP, one fallback and five forced GATT). It could deliver notifications
before readiness. The new client gates delivery on subscription completion.
The rollback rapid group reused the GATT link established by Identify. No
cache was manually cleared during the upgrade, number change or rollback.
The independent reader found no characteristic on rollback and read 0x0081
again after restoration. HALSim Identify and timing worked on original,
alternate, rollback and restored images. Both environment and saved-target
startup worked. Full status with a command acknowledgement was 92 bytes.

For the 20 new standard connections the median read took 29.61 ms and the
channel transaction took 29.54 ms. Median time from ready to first status
was 3.09 ms for spaced requests and 15.49 ms for rapid requests, compared
with 1.79 and 15.87 ms in the original mixed-transport cohorts. No status CCCD enable preceded successful
discovered channels. Each rapid request encountered teardown of the previous
link. Reducing the first reset retry delay from 500 to 100 ms reduced median
setup from 1,026 to 620 ms across two 128-attempt runs. The original rapid
run largely retained one link, so its setup times do not predict the cost of
a fresh connection. New discovery has a measurable setup cost.

## Traffic and backpressure

Each steady run used 10 seconds of warm-up and three contiguous 60-second
windows. Match the first valid echo of each accepted sequence within its
generation. Subtract 10 microseconds times the firmware age from elapsed host
time. Exclude 0xffff ages, unmatched and duplicate echoes. Check rollover
modulo 65,536 and flag negative results. Each run submitted 9,500 controls
including warm-up. The table excludes warm-up and post-stop samples.
All times are milliseconds. Status gaps in the last column are elapsed time
between adjacent notifications or SDUs.

| C++ client, firmware, actual transport | Distinct echoes | Adjusted RTT p50 / p95 / p99 / max | p95 by window | Status interval p50 / p95 / p99 / max |
|---|---:|---:|---:|---:|
| Original, original, L2CAP | 6,396 | 21.42 / 24.97 / 27.19 / 38.73 | 24.71 / 24.80 / 25.74 | 15.91 / 31.12 / 32.16 / 45.15 |
| Original, original, GATT | 6,000 | 20.11 / 35.46 / 36.74 / 49.24 | 35.40 / 35.98 / 33.18 | 15.91 / 31.57 / 32.85 / 45.06 |
| Direct discovery, original, fallback GATT | 8,997 | 23.04 / 29.13 / 30.35 / 45.45 | 27.89 / 29.09 / 29.33 | 15.86 / 31.07 / 32.10 / 45.22 |
| BlueZ prototype, original, acquired GATT | 6,648 | 24.41 / 31.83 / 33.01 / 46.94 | 30.94 / 31.62 / 32.83 | 15.95 / 31.11 / 32.15 / 46.10 |
| Direct discovery, standard, L2CAP | 6,137 | 20.62 / 33.52 / 35.67 / 39.09 | 34.86 / 25.83 / 23.11 | 16.00 / 30.95 / 32.00 / 44.20 |
| Review build, standard, L2CAP | 9,000 | 22.67 / 27.67 / 28.88 / 41.97 | 28.60 / 26.89 / 27.03 | 16.00 / 31.02 / 32.05 / 45.07 |
| Original, standard, L2CAP | 9,000 | 25.86 / 30.53 / 31.57 / 44.53 | 30.13 / 30.35 / 31.40 | 15.92 / 31.12 / 32.10 / 44.04 |
| Review build, standard, forced GATT | 8,650 | 23.86 / 29.98 / 31.23 / 44.09 | 28.77 / 29.85 / 30.27 | 15.99 / 31.00 / 32.06 / 44.83 |

These runs had zero observed status sequence gaps, negative adjusted samples
or locally rejected sends. The status reports only the latest control, so
distinct echo counts cannot establish loss. The first standard L2CAP window
had a higher tail than the baseline. Median performance alone misses this.
The last three rows used the same restored board image in sequence on
fresh physical connections. The review build read 0x0081 before its
channel open. Forced GATT wrote the packet CCCD and opened no channel.
The higher tail from the first candidate run did not recur in this
comparison. The results are sensitive to timing and do not establish a
general speedup. The original-firmware direct fallback run predates the
change to defer MTU exchange until fallback.

Short bursts used 50, 100, 200 and 50 Hz for 2, 2, 2 and 3 seconds. Time
from final submission to the last distinct echo was 36.8 ms for original
L2CAP, 32.8 ms for original direct GATT, 32.7 ms for discovery fallback,
48.4 ms for acquired GATT and 19.6 ms for discovered L2CAP. There were no
status sequence gaps or local rejections in these completed bursts.

The stronger test used the same C++ producer on original firmware for one
second at 50 Hz and one second targeting 1 kHz (about 820 sends), followed
by 2.5 seconds of observation. Direct GATT last-echo delays were 461, 462
and 448 ms. Acquired GATT gave 638, 641, 625 and 625 ms. Neither path
rejected submissions. The prototype also returned status on 18 of 20
original-firmware setup attempts, with a local connection abort and a
discovery disconnect. Those attempts included link reuse. Acquired writes
therefore failed the recovery criterion despite working at normal rates.
The observations do not isolate daemon, controller and firmware queues.
Board RX drops and one-way age require board-side instrumentation.

## Rollover and ownership

A single 1,320-second discovered L2CAP session on standard firmware sent
66,000 disabled controls and received 65,650 statuses including the final
observation period. Status sequence 65,535 advanced to zero, as did the
echoed control sequence. The final echo was 463 as expected. There were no
observed skipped status numbers, rejected sends or negative adjusted times.
The 55,703 distinct valid echoes yielded adjusted RTT of 23.10 / 30.98 /
33.28 / 48.67 ms (median / p95 / p99 / maximum). Status intervals were
15.97 / 31.09 / 32.16 / 61.12 ms. The longest intervals coincided with
reading the USB status volume during this run. Host builds also ran during
the soak. Use the quiet windows for comparisons. Driver RSS was 9,948 KiB
at both 421 and 1,089 seconds.

A separate test opened the device with BlueZ, read the SPSM, attempted
discovery in the direct client and read the SPSM with BlueZ again. The
direct client reported busy. The capture showed both reads on the same
link with no intervening disconnect. After release the direct client
connected normally. Five final reconnects all read and opened 0x0081.
HALSim saved-target startup again passed Identify. A separate observer
process scanning on the same adapter received four fresh busy reports for
the verified chip ID in eight seconds. After release the device appeared
in an idle scan, BlueZ reported the expected name and the connection
was closed. The standard image remained installed.

## Audit dispositions

Numbers refer to the Bluetooth LE specification review. The protocol
references are Core 7 [L2CAP §4.22](https://www.bluetooth.com/wp-content/uploads/Files/Specification/HTML/Core_v7.0/out/en/host/logicallinkcontrol-andadaptationprotocol-l2cap--specification.html),
[ATT](https://www.bluetooth.com/wp-content/uploads/Files/Specification/HTML/Core_v7.0/out/en/host/attributeprotocol-att--specification.html)
and [GATT](https://www.bluetooth.com/wp-content/uploads/Files/Specification/HTML/Core_v7.0/out/en/host/genericattribute-profile-gatt--specification.html).

| Finding | Resolution and limits |
|---|---|
| 1. Peer procedures | Direct ATT answers MTU requests and unsupported requests, ignores unsupported commands and keeps bounded protocol output separate from the application slot. It has no general attribute database or full server. |
| 2. Indications | Confirm on the receiving bearer even when the value is discarded. A blocked confirmation is retried with a deadline. Indications never become packet callbacks. |
| 3. Service Changed | Discover the optional 0x1801 service and 0x2a05 characteristic, enable indications separately, invalidate intersecting ranges and fail closed on Database Out Of Sync. Windows invalidates the generation and macOS checks the selected service object. Reconnection requires fresh discovery. |
| 4. Properties | Choose compatible Write Without Response and Notify instances within one service. One characteristic can satisfy both. A later duplicate service is not searched if the selected instance lacks the roles. |
| 5. UUID widths | Accept short and expanded Bluetooth Base UUID forms in declarations and descriptors. Retry the alternate service width on a genuine miss. Represent 32-bit UUIDs in expanded form on ATT. |
| 6. Capacity | Distinguish the Linux receive offer from the caller send cap. Limit values to 512 and the bearer payload. WinRT follows PDU size events. CoreBluetooth's write limit is an imperfect proxy across bearers. |
| 7. Notifications | Check readiness, selected handle or object, generation, security where exposed, nonempty payload and size before counting or dispatching. Validate all tuples of a multiple notification first. |
| 8. Opcode | Mask the previously used bit for classification and transaction matching while retaining the command distinction. |
| 9. SPSM | Read a dynamic two-byte value on each discovery attempt. The firmware appends the field after the existing CCCD and checks registration. Numeric configuration remains available. |
| 10. Identity | Carry address type through targeted scan, pairing and host operations. Reject ambiguous BlueZ objects and exclude unknown Windows types. Use opaque CoreBluetooth identifiers. Name disambiguation is limited to the observation window. |
| 11. Security | Check the BlueZ device path, adapter and bond after pairing. Require current socket security for protected traffic. A verified existing bond permits one encryption upgrade and request retry. Learned requirements last for the client object's lifetime. A new process needs explicit policy. Native stack security evidence varies. |
| 12. Persistence | A fresh attempt re-establishes discovery and subscriptions. Clear pending sends on loss. Never change persisted feature bits. Successful discovery plus L2CAP needs no local MTU exchange. Separate GATT clients reopening a retained physical connection can still repeat MTU exchange. Six requests on one link were observed during rollback. A fresh socket lacks reliable bearer history. |

Exact response lengths, opcode, handle range, descriptor bounds, ordering
and progress checks protect discovery. Before local MTU exchange, a reused
link can return larger discovery pages. The client validates complete pages
within its 517-byte buffer and derives no application capacity from them.
A scan snapshot may miss later scan responses or extended advertising.
The map retains one value per canonical UUID. Short Service Data prefixes
use wire order on Windows and platform UUID objects on macOS.

## Automated validation

The shared CMake Linux debug build passed all 148 wpinet cases (5,171
assertions), including 16 Bluetooth cases (331 assertions), and 33 HALSim
XRP cases (1,419 assertions). The Gradle Linux x86-64 debug tasks and
Bazel targets passed for both modules. Run the additional socket harness
from the allwpilib root with a shared build and compile database.

```sh
python3 wpinet/src/test/native/linux/run_bluetooth_regressions.py build-ninja
```

All 99 scenarios passed with diagnostic logging on and off. They include
MTUs 23, 95, 247, 515 and 517, a 600-byte L2CAP SDU, Service Changed
during resolution, encryption loss and reconnect, and blocked confirmations.
Firmware builds passed for Beta, production and Beta probe. Native sanitizer
tests covered the transport variants and 1,024 CID allocations. The four
Python probe tests also passed.

## Coverage limits

Linux socket tests cover malformed peers, unavailable channels, cancellation,
deadline expiry, backpressure and simulated encryption. The stock Beta does
not require bonding. Verify privacy rotation, restored subscriptions and key
changes on a bonded peripheral, plus multiple physical adapters. Windows and
macOS require native compilation and radio testing. A second independent
busy-advertisement observer and USB serial drop counters were unavailable.
Rename and reboot via configuration write were not exercised on the board.

## Rapid reconnect follow-up

December 15–16, 2026

The tables above describe the first implementation. The 21/37 ms historical
run opened one GATT subscription, then reused its physical link for 127
numeric opens. The 620/712 ms run rebuilt the link on every attempt. Neither
measures the cost of fresh discovery on an already connected link.

The follow-up used the same disabled Beta, adapter and timing boundary.
The baseline paired the installed standard image (`06cc57084cc1`) with
the reviewed discovery client (`be111d29867e`). The final pair used
`7c441741a22c` and the restored standard 0x0081 Beta UF2, SHA-256
`96c39c2dcf830d568907dd478cd32424f94fc6c964cdabdb61e5f36f80088e1f`.
All abbreviated hashes refer to SHA-256. The host libraries were pinned
separately and built with matching headers.

### What changed

The host sent a channel disconnect. The baseline firmware then requested
physical disconnect unless GATT was active or subscribed. HCI showed remote
termination (0x13) without a local HCI Disconnect command. During rapid
restart the next client typically began discovery on the closing link and
had to wait for a 100 ms retry. A packet subscription would obscure this
effect and was never used to keep an L2CAP connection alive.

Two short controls isolated the effects before the full comparison.

| 12 process launches | Physical links | Retries | Ready median/p95, ms |
|---|---:|---:|---:|
| Reviewed client, delayed release | 1 | 0 | 502.63 first, 274.13/288.28 on 11 retained |
| Optimized client, immediate release | 12 | 11 | 582.31/693.34 |
| Optimized client, delayed release | 1 | 0 | 532.70 first, 228.34/241.86 on 11 retained |

All 36 attempts returned status and echoed control after a fresh 0x0081
read and matching open. Retaining the link accounted for most of the gain.
Following [GATT §4.6.1](https://www.bluetooth.com/wp-content/uploads/Files/Specification/HTML/Core_v7.0/out/en/host/genericattribute-profile-gatt--specification.html),
the client finishes characteristic discovery when the validated last
value occupies the service end. No later declaration can fit. Other
ranges continue pagination, including checks for duplicate metadata.
This removed one transaction on the Beta without caching handles or values.

The firmware invalidates the controlling session at channel close. Pending
traffic is discarded and the main loop processes session loss before new
control. An independent GATT owner survives. An otherwise idle link gets
300 ms from close. A real SPSM read or incoming channel allows up to
150 ms for completion, capped at 450 ms from close. This bounds the firmware
timer, not the main-loop scheduling or controller teardown time.

Each additional sleep below was tried four times after a rapid series.
All 36 returned status with one fresh read and matching open per attempt.

| Extra sleep | Observed outcome | Ready range, ms |
|---|---|---:|
| 50, 100 ms | All 8 retained | 229–243 |
| 150, 200, 250, 300 ms | All 16 retried once across release | 522–810 |
| 350, 500, 800 ms | All 12 new links without retry | 401–507 |

An early service search alone cannot hold the link. A later restart can
therefore be faster than one that overlaps teardown. Extending the timeout
to cover every possible restart would delay access by another controller.

### Matched measurements

Times are median/p95 milliseconds from the application request, including
retry time. First status means a valid full sensor report. First echo
requires a control sequence submitted in that attempt and a valid age.
Links count distinct physical connections carrying successful opens.
The baseline cold series also saw one failed setup (0x3e), giving 21 starts.

| Client and firmware | Success | Links | Retries | Ready | First status | First echo |
|---|---:|---:|---:|---:|---:|---:|
| Baseline rapid | 128/128 | 128 | 127 | 618.88/722.85 | 635.08/739.02 | 651.60/754.86 |
| Final rapid | 128/128 | 1 | 0 | 239.25/243.53 | 243.22/260.34 | 274.88/289.00 |
| Baseline spaced | 20/20 | 20 | 1 | 598.36/700.59 | 611.91/717.46 | 629.58/732.32 |
| Final spaced | 20/20 | 20 | 0 | 550.05/683.84 | 554.93/688.02 | 589.98/715.59 |
| Baseline same process | 20/20 | 20 | 19 | 636.26/719.92 | 646.23/721.91 | 670.64/767.66 |
| Final same process | 20/20 | 1 | 0 | 239.62/254.34 | 256.62/271.46 | 271.82/286.46 |

Rapid readiness improved by 61.3% at the median. The first final rapid
attempt on a new link took 612.62 ms to ready, 629.54 to status and
643.52 to echo. The 127 retained attempts measured 239.13/243.53,
243.21/260.32 and 274.85/288.90 respectively.

| Rapid stage, ms | Baseline fresh (128) | Final fresh (1) | Final retained (127) |
|---|---:|---:|---:|
| Request to first ATT search on successful link | 273.36/376.55 | 295.33 | 1.10/1.49 |
| First response time | 105.57/106.77 | 105.93 | 27.82/32.17 |
| Response to SPSM request | 180.40/181.52 | 150.22 | 150.39/151.55 |
| SPSM transaction | 29.62/30.64 | 30.78 | 29.56/30.72 |
| Channel transaction | 29.50/30.71 | 29.66 | 29.52/30.63 |

Each successful rapid search used three service requests and four
characteristic requests before, three and three after. The baseline
also sent searches on links about to close. Stage percentiles are
independent. The first row includes any failed attempt and retry delay.

In the final same-process run the first open took 545.06 ms to ready,
560.91 to status and 577.03 to echo. The 19 retained opens measured
239.51/254.34, 256.58/271.46 and 271.81/286.46. All spaced attempts
required new links. Each side of the comparison had 168 fresh reads and
168 matching 0x0081 opens, zero fallbacks, zero packet subscriptions,
zero locally initiated MTU exchanges, zero local control rejections and
no observed status sequence gaps within attempts.

| Workload | Host shutdown before | Host shutdown after | Stop to next request before | Stop to next request after |
|---|---:|---:|---:|---:|
| Rapid | 0.41/0.68 | 0.52/1.06 | 11.86/13.66 | 12.54/14.27 |
| Spaced | 0.48/0.80 | 0.51/1.17 | 5014.70/5017.36 | 5014.08/5017.76 |
| Same process | 0.28/0.60 | 0.27/0.42 | 0.28/0.65 | 0.28/0.68 |

**Physical release takes longer.** Across the 20 spaced attempts, stop to
remote HCI disconnect went from 58.12/59.04 to 343.42/344.25 ms. The host
does not wait for that event. The final rapid and same-process links closed
after 343 and 344 ms respectively. Clean new connections at 350 ms and
later were checked on the same adapter. A second controller handoff was
not measured.

### Control traffic

The same 10 s warm-up and three 60 s windows were used. Latency uses
the first echo of each sequence submitted in the measurement interval,
adjusted for reported firmware age. Status intervals use arrivals in the
measurement interval. Times are in milliseconds.

| 50 Hz | Distinct echoes | Adjusted RTT median/p95/p99/max | Window p95s | Status interval median/p95/p99/max |
|---|---:|---:|---:|---:|
| Baseline | 8,997 | 22.62/27.06/28.11/41.12 | 26.74/27.76/27.15 | 16.02/30.95/32.01/44.83 |
| Final | 7,152 | 22.38/25.50/26.50/39.44 | 25.08/25.28/26.32 | 15.80/31.10/32.09/44.15 |

The 9 s overload workload used 50/100/200/50 Hz for 2/2/2/3 s.
Recovery measures from the 6 s rate change to the first echo of a
post-change submission. Tail measures from the final submission to its
first echo. Neither is a queue depth measurement.

| Burst | Distinct echoes | Adjusted RTT median/p95/p99/max | Recovery | Tail |
|---|---:|---:|---:|---:|
| Baseline | 449 | 21.47/29.58/30.53/41.27 | 32.0 | 36.98 |
| Final | 377 | 16.60/25.29/26.99/29.58 | 47.0 | 22.88 |

The baseline and final captures each contain the complete ordered host
HCI sequence of 9,500 disabled controls at 50 Hz and 850 in the burst.
Neither had local rejections or gaps in status sequence. Both echoed the
last control. HCI transmission does not establish individual application
on the robot. Status samples the latest control and can repeat a sequence
or skip intermediate sequences. Including repeats, time from submission
to received status at 50 Hz changed from 32.92/39.62 to 27.80/53.53 ms
(median/p95). The higher unadjusted p95 and reduced distinct echo count
are visible even though adjusted RTT improved.

To investigate, three more pairs alternated reviewed and final clients on
the final firmware. Each used a fresh link, 10 s warm-up, 60 s of steady
traffic and a separate burst. The following samples use a 60 s status
arrival window for both adjusted and raw times.

| Client | Distinct echoes by run | Adjusted p95, ms | Raw p95 including repeats, ms | Burst recovery, ms |
|---|---|---|---|---|
| Reviewed | 2,000 / 3,000 / 2,138 | 29.30 / 26.91 / 25.06 | 45.79 / 38.89 / 40.73 | 46.79 / 46.66 / 47.95 |
| Final | 3,000 / 2,006 / 2,999 | 31.22 / 24.87 / 29.12 | 43.51 / 53.60 / 37.83 | 45.85 / 46.87 / 45.84 |

All six pairs of steady and burst workloads had complete ordered outbound
HCI sequences and no status sequence gaps. Echo coverage varied in both
directions. Sampling phase is a plausible contributor given a 15 ms link
interval and 20 ms control and status periods. These observations cannot
isolate the cause or guarantee a latency bound.

### Compatibility and review checks

The alternate test image (`a6853687fe03`) returned 0x0082 before all 12
opens on one link. Stock rollback (`ab609397cbaa`) produced 12 GATT
connections on one link, without any channel attempts. After restoration
the client again read 0x0081. HALSim Identify and timing passed on the
initial retention experiment, alternate, rollback and final standard
builds. The packet driver saw the 92-byte response with Identify ACK.
The standalone driver and saved-target HALSim run also read 0x0081.
The original numeric client opened L2CAP on the restored standard build
and echoed sequence 99. This legacy compatibility check was separate from
the discovery cohorts. The final scan confirmed the original name and
disconnected state. No manual cache clearing, pairing change, rename or
enable was performed.

**Retained GATT MTU exchange remains open.** The direct Linux path does
not share an MTU exchange record across independent clients using a
retained bearer. Repeated requests on that bearer remain a correctness
limitation. For each standard image the five forced-GATT launches produced
five MTU requests and five subscription writes on one link. All five
returned status in each run. The stock rollback series showed 12 requests
on one link. Track this separately from L2CAP retention. The new idle policy applies
only after channel closure without an active GATT owner or subscription.

All four supplied cases failed on the reviewed implementation with
diagnostics both off and on. Forced GATT and metadata fallback now check
capacity just before ready even if a peer request reduced the effective
payload to 20 bytes during CCCD subscription. The client accepts an empty Generic
Attribute service and rejects reversed ranges and an empty packet service.
A small ATT MTU still permits L2CAP. The socket suite also
checks that the redundant final-value search is absent.

The startup gate records a real disabled Driver Station cycle and reserves
an ordered disabled submission when the single slot becomes available.
A best-effort dispatch cannot unlock the gate. The CoreBluetooth fake
checks blocked writes, ordering, expiry and reconnect. Missing subscription
on an ordered write fails the connection. Only fakes exercised enabled
controls. Firmware tests cover session loss before watchdog expiry,
late sends, new sequence state, failed reopen, the idle cap, reused
handles, explicit disconnect and independent GATT ownership.

Linux CMake and Gradle passed 148 wpinet tests (5,171 assertions) and
34 HALSim XRP tests (1,434 assertions). The Bluetooth subset passed 16
tests (331 assertions). Both Bazel targets passed. All 105 socket cases
passed in both diagnostic modes. The Beta, production, Beta probe and
isolated alternate firmware builds passed. Native ASan/UBSan tests passed
across five transport variants including the CID regression suite with
1,024 allocations. Four Python probe tests passed. Native macOS and Windows
builds, platform tests and radio behavior remain unverified on this Linux
host. Bonded-device behavior remains unverified.

### How to repeat the follow-up

Use a dedicated, USB-powered Beta with Driver Station disabled and all
other controllers stopped. Check the identity, firmware and rollback image
before each change. Do not use the alternate image for release testing.
Keep the capture, diagnostics and address private. Start
`sudo btmon -i hci0 -T -w bench.btsnoop >/dev/null` in a separate
terminal. From the allwpilib root with a shared Linux debug CMake build
and exported compile commands, use the
[disabled driver](../../simulation/halsim_xrp/tools/ble_reconnect.cpp).
The timed runs used a local version with equivalent traffic and a separate
Identify variant. Build each client against its own headers and shared
library and check resolution with `ldd`.

```sh
set -eu
: "${PUBLIC_ADDRESS:?Set the verified public Beta address}"
cmake --build build-ninja --target wpinet wpinet_test halsim_xrp halsim_xrp_test
incs=$(python3 -c 'import json
cmd = next(r["command"] for r in json.load(open("build-ninja/compile_commands.json"))
           if r["file"].endswith("/XRPTest.cpp"))
print(" ".join(f for f in cmd.split() if f.startswith("-I")))')
work=$(mktemp -d)
c++ -std=c++23 $incs simulation/halsim_xrp/tools/ble_reconnect.cpp \
  -Lbuild-ninja/lib -Wl,-rpath,"$PWD/build-ninja/lib" -lwpinetd -o "$work/bench"
ldd "$work/bench" | grep wpinet
cd "$work"
run() {
  timeout "$1" ./bench --disabled "$PUBLIC_ADDRESS" "$2" >"$3" 2>"$3.err"
}
export WPI_BLUETOOTH_DEBUG=1
for i in $(seq 1 128); do sleep 0; run 18 rapid "rapid-$i"; done
for i in $(seq 1 20); do sleep 5; run 18 rapid "cold-$i"; done
sleep 4
run 100 same same
export WPI_BLUETOOTH_DEBUG=0
sleep 5
run 215 steady steady
sleep 5
run 25 burst burst
sleep 5
export WPI_BLUETOOTH_DEBUG=1
for i in $(seq 1 5); do run 18 gatt "forced-$i"; done
```

Use BEGIN's realtime timestamp for HCI alignment only. Use the monotonic
start and elapsed microseconds for client timings. C is ready with transport
1 for L2CAP or 2 for GATT. S records sequence and local admission. R records
status sequence, echoed sequence, age in 10 µs units (65535 unavailable)
and packet length. Use the first valid R and the first R with valid age
separately. END precedes Disconnect and CLOSED follows six nonblocking
loop iterations. Include the process exit and launch in the gap to the next
BEGIN. The short workload sends for 220 ms and observes for another 500 ms.
Use median and nearest-rank p95, pairing each echo only once with a successful
submission. Correlate every open with a preceding two-byte response on that
same physical connection since the previous open. Count controller
completion events separately from distinct successful application links.

Run `build-ninja/bin/wpinet_test`, `build-ninja/bin/halsim_xrp_test` and
the socket command above. In the firmware checkout run
`python3 test/run_native.py`, `python3 -m unittest discover -s test -p 'test_busy_probe.py'`
and `pio run -e xrp_beta -e xrp_prod -e xrp_beta_probe`.

## Saved-target startup and idle busy advertising

The December 16 follow-up used the same dedicated USB Beta, one Linux
adapter, a saved public target and disabled controls with zero outputs.
The previous retained-link image was `96c39c2dcf83`. The corrected
standard 0x0081 Beta UF2 has SHA-256
`f077b3b72cf20637a2b11843141e057e4c29077ce1f547cbdda90536f64c47fb`.
The prior standard and stock rollback images were retained and checked.
No experimental service number, rename or configuration write was needed.

### Reproduction and timing

* Start a private btmon capture before the first launch. Verify the chip
  ID and saved public address. Copy the saved `WPILibXRPBluetooth.json` to
  a private temporary directory and set `XDG_CONFIG_HOME` there. Unset
  `HALSIMXRP_BT_ADDRESS`, `HALSIMXRP_BLUETOOTH_ADDRESS`,
  `HALSIMXRP_BT_ADDRESS_TYPE` and `HALSIM_EXTENSIONS`. Confirm the saved
  target still matches and compare the original file after testing.
* Use a fresh headless process per launch with the actual Linux shared
  extension. Call HAL_Initialize, reset simulated Driver Station data, set
  disabled, then call HALSIM_InitExtension. A Linux timing harness intercepts
  HALSimXRP::Start and the targeted ScanDevices overload, forwarding both
  to the loaded libraries via RTLD_NEXT. It observes the extension-created
  client, without calling ConnectBluetooth, RememberBluetoothTarget or
  replacing the scanner. This exercises actual saved-file loading,
  availability checking and automatic connection. It excludes GUI and
  application startup before the extension.
* Run HAL_SimPeriodicAfter every 20 ms and poll snapshots at approximately
  250 µs. Measure from entry to the targeted scan to scan return, connected
  status, the first parsed status and the first latency sample. HALSim
  requires a valid age and a control sequence in its per-session submission
  history. A busy result ends the attempt. After a matching echo and at
  least 220 ms connected, record the stop time, call DisconnectBluetooth,
  wait for disconnection and shut down HAL.
* Repeat 128 times with no intentional delay, then five times at each
  additional delay below. Use monotonic timestamps for host timings and
  a paired realtime timestamp to align HCI events. Measure from the
  previous disconnect call to scan entry and separately to the first
  controller scan-enable command. Intersect the scanning interval with
  channel disconnect response to physical disconnect. Count fresh
  same-link SPSM reads, matching opens, retries and physical starts per
  attempt. A scan overlapping retention need not finish on that link.
* For the direct comparison use the rapid loop above with the corrected
  driver. Each attempt starts with an empty map of sequence to successful
  submission time. A rejected submission invalidates its sequence even
  across wrap. An echo must follow an accepted send and have a valid age
  consistent with elapsed time, allowing 5 µs for firmware rounding.
  Direct timing starts at the connection request and excludes scanning.

### Baseline observations

An initial three-launch check reproduced one false busy result. The
target's anonymous busy advertisement arrived about 52 ms after process
timing began, after the channel disconnect response at 19 ms. HALSim
stopped without opening a channel. This initial check used the original
saved settings read-only. The isolated-copy baseline matrix then had no
false detections across 173 attempts. Eight further pairs per image held each connection for 1.05 s
before disconnecting. All 16 launches on each image passed. The false
warning was intermittent on this adapter. The deterministic native regression failed at the 100 ms
idle poll before the change. The firmware now suppresses busy restart
during retained idle time, including the interval between the disconnect
request and completion. Physical disconnect restores normal discovery.


### Saved-target results

All 173 launches per image connected automatically over L2CAP. Each had a
fresh two-byte 0x0081 read followed by a matching channel open, valid
status and matching control echo. No busy report, GATT fallback or reused
physical link occurred in either matrix. The baseline had 174 physical
starts including a failed setup (0x3e) and one 100 ms retry. The corrected
image had 173 starts and zero retries. In the capture all 1,892 baseline
and 1,894 final periodic controls had the disabled flag, zero motor values
and HALSim's default neutral servo positions (90° encoded). Reassembling
the status SDUs independently confirmed the first matching control echo
on every launch.

Immediate launches, median/p95 in milliseconds. Gap statistics omit the
first launch. The two origins are the previous disconnect call for gaps
and the start of the current availability scan for startup times.

| Measurement | Previous | Corrected |
|---|---:|---:|
| Disconnect to scan entry | 19.85/23.54 | 20.51/22.48 |
| Disconnect to HCI scan enable | 34.50/38.40 | 35.26/37.06 |
| Channel disconnect response to HCI scan enable | 14.84/19.62 | 15.43/17.94 |
| Scan overlap with retained link | 299.00/302.00 | 298.00/301.00 |
| Availability scan | 406.17/462.65 | 400.87/456.69 |
| Ready | 840.96/943.60 | 843.13/942.97 |
| First status | 855.88/945.42 | 855.75/948.42 |
| First matching echo | 887.95/990.32 | 887.76/991.97 |
| Disconnect to physical release | 333.65/334.42 | 333.41/334.59 |

All 127 immediate follow-on scans overlapped retention on each image.
The scan waited for normal advertising before connecting. The direct
client below can discover on a retained link without this scan.

Medians by requested extra delay, in milliseconds. Gap, overlap count,
status and echo are for the corrected build. The two scan and readiness
columns show previous and corrected medians in that order.

| Delay | Attempts | Actual gap | Overlaps | Scan before → after | Ready before → after | Status | Echo |
|---:|---:|---:|---:|---:|---:|---:|---:|
| 0 | 128 | 20.5 | 127 | 406.2 → 400.9 | 841.0 → 843.1 | 855.8 | 887.8 |
| 50 | 5 | 75.3 | 5 | 351.1 → 364.1 | 760.1 → 814.7 | 816.8 | 850.0 |
| 100 | 5 | 123.3 | 5 | 294.7 → 312.5 | 763.1 → 767.5 | 770.5 | 829.6 |
| 150 | 5 | 174.5 | 5 | 270.0 → 243.8 | 716.7 → 672.0 | 689.0 | 703.6 |
| 200 | 5 | 224.6 | 5 | 205.7 → 196.0 | 635.2 → 616.9 | 620.8 | 666.5 |
| 250 | 5 | 273.5 | 5 | 157.1 → 151.2 | 589.2 → 558.8 | 574.8 | 600.2 |
| 300 | 5 | 323.4 | 1 | 121.7 → 120.4 | 548.4 → 536.4 | 553.4 | 569.3 |
| 350 | 5 | 372.4 | 0 | 103.0 → 158.6 | 545.5 → 591.5 | 593.6 | 623.4 |
| 500 | 5 | 524.6 | 0 | 97.2 → 95.0 | 518.9 → 577.7 | 578.0 | 622.7 |
| 1000 | 5 | 1022.9 | 0 | 108.5 → 107.5 | 554.8 → 570.6 | 572.7 | 632.8 |


### Corrected direct benchmark

Each image passed 128/128 rapid process launches with the corrected
driver, one physical connection, 128 fresh reads and matching 0x0081
opens, no retry and no GATT fallback. No packet subscriptions or MTU
requests were needed. Times are median/p95 in milliseconds except for
the single physical release after each series.

| Measurement | Previous | Corrected |
|---|---:|---:|
| Direct readiness | 229.69/243.71 | 228.21/241.70 |
| First valid status | 244.16/260.31 | 231.71/247.63 |
| First matching echo | 273.68/289.08 | 274.50/286.60 |
| Host shutdown | 0.49/0.98 | 0.50/1.00 |
| Disconnect to next request | 11.85/13.93 | 11.97/14.04 |
| Final physical release | 342.95 | 343.40 |

The earlier 239.25/243.53 ms result used a less strict driver. The new
comparison uses the same corrected binary on both firmware versions.

Twenty additional direct launches with a one-second pause all succeeded
on fresh links. Median/p95 physical release measured 343.50/343.62 ms.
Readiness was 455.97/529.70 ms and each launch had a fresh SPSM read
and matching channel, with no retries or fallback. A separate 20-attempt
same-process run used one link with 20 fresh reads and matching opens.
The forced GATT smoke test passed with a matching echo.

### Ownership and cancellation

Two processes shared one local adapter. An independent physical controller
was unavailable. The first direct client opened a channel, closed it and
immediately handed off to a disabled 10 s L2CAP workload through a fresh
SPSM read on the retained link. A second saved-target process withheld
periodic controls. It received fresh anonymous busy data, stopped after
1,682 ms without attempting a channel and left the owner running through
echo 499. This checks restoration of busy advertising on real hardware.
After explicit owner release, automatic connection succeeded.

Cancellation 10 ms into the scan cleared the startup request. The actual
scan returned at 151 ms. No connection request occurred through 4.6 s
of observation, beyond the startup deadline. A subsequent automatic
launch connected in 746 ms and reported a matching echo at 809 ms.

With a forced GATT owner, four of five saved-target observers received
a fresh busy report (145, 982, 489 and 1,656 ms scans). One scan ran
for 4,024 ms without a target advertising report in HCI. Linux refused
the subsequent connection with ATT EBUSY. Repeating the same 1.6 s offset
produced a busy report. No second channel opened and every
owner echoed sequence 499. Connection after release succeeded. This is
a real missed busy indication. The single adapter cannot establish what
a separate radio would have seen. The firmware tests independently assert
continuous non-connectable advertising when an unused channel closes
under a GATT owner. Busy discovery remains advisory.

### Automated checks and limits

The native firmware sanitizer suite covers the closure, silent 100 ms
poll, extension cap, pending and failed reopen, successful reopen, active
GATT ownership, new subscription and normal discovery after physical
disconnect. All five transport variants and 1,024 CID allocations passed.
The four probe tests and standard Beta, production and Beta probe builds
passed. Only the standard Beta build ran on hardware.

The driver regression tests cover no submissions, all sends rejected with
an unrelated echo, a rejected sequence, unrelated and early replies,
invalid or inconsistent ages, a new attempt, accepted replies and sequence
wrap. CMake and Gradle passed 36 HALSim cases (1,447 assertions) and
148 wpinet cases (5,171 assertions). Both Bazel targets passed. All 105
Linux socket cases passed with diagnostics off and on. Older firmware
and alternate SPSM operation were exercised in the preceding follow-up.
No new rollback or alternate flash was needed. Native Windows, macOS,
bonded devices and two-radio handoff remain unverified. Retained GATT
MTU handling is unchanged.
