"""Bounded serial diagnosis that always releases the USB port."""
import time
import serial
from serial.tools.list_ports import comports

Import("env")


def probe(source, target, env):
    port = env.subst("$UPLOAD_PORT")
    if not port:
        ports = [p.device for p in comports() if p.vid == 0x303A and p.pid == 0x1001]
        if len(ports) != 1:
            raise RuntimeError("Select one ESP32-C3 with --upload-port; found: " + str(ports))
        port = ports[0]
    print("Reading " + port + " for 10 seconds; the port closes automatically.")
    health = False
    with serial.Serial(port, 115200, timeout=0.25, exclusive=True) as connection:
        deadline = time.monotonic() + 10
        while time.monotonic() < deadline:
            line = connection.readline().decode("utf-8", errors="replace").strip()
            if line:
                print(line, flush=True)
                health = health or line.startswith("[health]")
    if not health:
        raise RuntimeError("No firmware health message received; inspect boot/reset state.")


env.AddCustomTarget(
    name="serial-check",
    dependencies=None,
    actions=probe,
    title="Serial health check",
    description="Read health messages for 10 seconds, then close the port.",
)
