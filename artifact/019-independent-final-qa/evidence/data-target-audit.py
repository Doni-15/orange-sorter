"""Read-only evidence extraction for the target ABI, stack, TLS, and lwIP SNTP."""
import re
import subprocess
from pathlib import Path
import sys

xtensa, framework, sdk, blynk, *images = map(Path, sys.argv[1:])
nm = str(xtensa) + "-nm"
objdump = str(xtensa) + "-objdump"


def tool(*args):
    return subprocess.run(args, check=True, text=True, capture_output=True).stdout


def snippet(path, start, end):
    print(f"\n{path.name}:{start}–{end}")
    for number, line in enumerate(path.read_text().splitlines()[start - 1:end], start):
        print(f"{number:4d} {line}")


def section(disassembled, name):
    for match in re.finditer(r"^[0-9a-f]+ <([^\n]+)>:\n(.*?)(?:\n\n|\Z)",
                             disassembled, re.M | re.S):
        if name in match[1]:
            return match[1], match[2]
    raise ValueError(f"missing {name}")


for image in images:
    print("\nIMAGE", image)
    print(tool("sha256sum", str(image)).strip())
    symbols = tool(nm, "-CS", str(image))
    for line in symbols.splitlines():
        if "gWorkerStack" in line or "workerTaskEntry" in line:
            print(line)

dis = tool(objdump, "-dC", str(images[0]))
chain = [
    ("::workerTaskEntry(void*)", "::stepWorker"),
    ("::NetworkWorkerBridge::stepWorker(", "backend dispatch"),
    ("::backendBlynkConnect(", "3runEb"),
    ("BoundedWiFiClientSecureEEE3runEb", "_connectToPort"),
    ("::_connectToPort(unsigned short)", "callx8"),
    ("NetworkClientSecure::connect(char const*, unsigned short)", "NetworkClientSecure::connect(char const*, unsigned short, char const*, char const*, char const*)"),
    ("NetworkClientSecure::connect(char const*, unsigned short, char const*, char const*, char const*)",
     "NetworkClientSecure::connect(IPAddress, unsigned short, char const*, char const*, char const*, char const*)"),
    ("NetworkClientSecure::connect(IPAddress, unsigned short, char const*, char const*, char const*, char const*)",
     "ssl_starttls_handshake"),
    ("ssl_starttls_handshake(sslclient_context*)", "mbedtls_ssl_handshake"),
]
subtotal = 0
print("\nTARGET STACK PATH")
for name, edge in chain:
    header, body = section(dis, name)
    frame = re.search(r"entry\s+a1, (0x[0-9a-f]+|[0-9]+)", body)[1]
    subtotal += int(frame, 0)
    print(f"{int(frame, 0):4d} B {header}")
    if edge == "backend dispatch":
        dispatch = re.search(r"^.*l32i\.n\s+a8, a3, 28\n[^\n]+\n[^\n]+callx8\s+a8$", body, re.M)
        print("         " + dispatch[0].strip().replace("\n", "\n         "))
    else:
        print("         " + next(line.strip() for line in body.splitlines() if edge in line and "call" in line))
print(f"Stack frames subtotal {subtotal} bytes before mbedTLS internals, with 1536 bytes allocated.")
header, task_start = section(dis, "::Esp32NetworkWorker::start(")
print("\n" + header)
for line in task_start.splitlines():
    if "0x600" in line or "xTaskCreateStaticPinnedToCore" in line:
        print(line)

freertos = sdk / "include/freertos"
snippet(freertos / "esp_additions/include/freertos/idf_additions.h", 86, 106)
snippet(freertos / "FreeRTOS-Kernel/portable/xtensa/include/freertos/portmacro.h", 84, 93)
snippet(freertos / "FreeRTOS-Kernel/include/freertos/task.h", 1495, 1513)
snippet(framework / "cores/esp32/esp32-hal-time.c", 62, 70)

lwip = sdk / "lib/liblwip.a"
print("\nLOCKED LIBLWIP")
print(tool("sha256sum", str(lwip)).strip())
rtos_dis = tool(objdump, "-dr", str(lwip))
for name in ("sntp_setservername", "sntp_request", "sntp_get_sync_status"):
    header, body = section(rtos_dis, name)
    print("\n" + header)
    print(body)

snippet(framework / "libraries/NetworkClientSecure/src/NetworkClientSecure.cpp", 138, 152)
snippet(framework / "libraries/Network/src/NetworkManager.cpp", 98, 116)
snippet(framework / "libraries/NetworkClientSecure/src/ssl_client.cpp", 199, 214)
snippet(framework / "libraries/NetworkClientSecure/src/ssl_client.cpp", 303, 339)
snippet(blynk / "Blynk/BlynkProtocol.h", 210, 235)
snippet(blynk / "Blynk/BlynkProtocol.h", 502, 518)
