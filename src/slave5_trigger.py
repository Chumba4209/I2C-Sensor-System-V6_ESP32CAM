import time
import logging

from smbus2 import SMBus, i2c_msg

logging.basicConfig(level=logging.INFO)
log = logging.getLogger("slave5_trigger")

I2C_BUS_NUM = 1
SLAVE5_ADDR = 0x0C          # must match the ESP32-CAM firmware
CMD_CAPTURE = 0x01

CO2_SPIKE_THRESHOLD_PPM = 1000.0   # adjust to your environment's baseline
COOLDOWN_SECONDS = 60.0            # minimum time between triggers

# Status codes returned by the ESP32-CAM on read
STATUS_IDLE = 0x00
STATUS_IN_PROGRESS = 0x01
STATUS_SUCCESS = 0x02
STATUS_FAIL = 0xFF

_last_trigger_ts = 0.0


def send_capture_trigger(bus: SMBus) -> None:
    write = i2c_msg.write(SLAVE5_ADDR, [CMD_CAPTURE])
    bus.i2c_rdwr(write)
    log.info("Capture trigger sent to Slave5 (ESP32-CAM)")


def read_capture_status(bus: SMBus) -> int:
    read = i2c_msg.read(SLAVE5_ADDR, 1)
    bus.i2c_rdwr(read)
    return bytes(read)[0]


def maybe_trigger_capture(co2_ppm: float, bus: SMBus) -> bool:
    """Call this every time you get a fresh CO2 reading. Returns True if a trigger was sent."""
    global _last_trigger_ts

    now = time.time()
    if co2_ppm < CO2_SPIKE_THRESHOLD_PPM:
        return False

    if (now - _last_trigger_ts) < COOLDOWN_SECONDS:
        log.debug("Spike seen (%.0f ppm) but still in cooldown, skipping trigger", co2_ppm)
        return False

    try:
        send_capture_trigger(bus)
        _last_trigger_ts = now
        return True
    except Exception as e:
        log.error("Failed to trigger Slave5 capture: %s", e)
        return False


def poll_capture_status(bus: SMBus) -> int:
    """Optional: check in on the last capture's outcome (e.g. to log/display it)."""
    try:
        status = read_capture_status(bus)
        if status == STATUS_SUCCESS:
            log.info("Slave5 last capture succeeded")
        elif status == STATUS_FAIL:
            log.warning("Slave5 last capture failed")
        return status
    except Exception as e:
        log.error("Failed to read Slave5 status: %s", e)
        return STATUS_FAIL


if __name__ == "__main__":
    # Standalone test loop — replace fake_co2_reading() with your real sensor read
    import random

    def fake_co2_reading() -> float:
        return random.uniform(400, 1500)

    with SMBus(I2C_BUS_NUM) as bus:
        while True:
            co2 = fake_co2_reading()
            log.info("CO2 = %.0f ppm", co2)
            maybe_trigger_capture(co2, bus)
            poll_capture_status(bus)
            time.sleep(5)
