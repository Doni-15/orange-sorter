"""Extract local SDK synchronization and SNTP pointer/stop behavior from Xtensa objects."""
from pathlib import Path
import re
import subprocess
import sys

objdump, sdk, worker = map(Path, sys.argv[1:])
lib = sdk / "lib/liblwip.a"
sdk_config = sdk / "dio_qspi/include/sdkconfig.h"


def run(*args):
    return subprocess.run(args, check=True, capture_output=True, text=True).stdout


def blocks(output, name):
    matches = re.findall(rf"^[0-9a-f]+ <{name}>:\n(.*?)(?:\n\n|\Z)", output, re.M | re.S)
    if len(matches) != 1:
        raise ValueError(f"Expected exactly one symbol {name}, found {len(matches)}")
    return matches[0]


def require(condition, label):
    if not condition:
        raise ValueError(f"Missing ABI evidence for {label}")


config = sdk_config.read_text()
for flag in ("CONFIG_LWIP_TCPIP_CORE_LOCKING", "CONFIG_LWIP_CHECK_THREAD_SAFETY"):
    line = f"#define {flag} 1"
    require(line in config, flag)
    print(line)
print(run("sha256sum", str(lib), str(worker)).strip())

sdk_dis = run(str(objdump), "-dr", str(lib))
sdk_blocks = {
    "tcpip_callback_wait": ("sys_mutex_lock", "callx8\ta2", "sys_mutex_unlock"),
    "tcpip_thread": ("sys_check_timeouts", "sys_mutex_lock", "sys_mutex_unlock"),
    "esp_sntp_stop": ("tcpip_callback",),
    "sntp_stop": ("sys_thread_tcpip", "sys_untimeout", "udp_remove"),
    "sntp_setserver": ("sys_thread_tcpip", "beqz.n\ta3", "memcpy", "s32i.n\ta8, a7, 0"),
    "sntp_setservername": ("s32i\ta3, a8, 0",),
    "sntp_dns_found": ("sntp_send_request", "sntp_try_next_server"),
    "sntp_send_request": ("udp_sendto",),
    "sntp_request": ("dns_gethostbyname",),
    "sntp_recv": ("sntp_set_system_time",),
}
for symbol, required in sdk_blocks.items():
    body = blocks(sdk_dis, symbol)
    require(all(token in body for token in required), (symbol, required))
    print(f"\n{symbol}\n{body.strip()}")

dns_body = blocks(sdk_dis, "dns_gethostbyname_addrtype")
for token in ("mov.n\ta7, a2", "addi\ta10, a5, 38", "mov.n\ta11, a7", "memcpy"):
    require(token in dns_body, f"DNS copy: {token}")
print("\nDNS hostname copy")
print("\n".join(line for line in dns_body.splitlines()
                if re.match(r"\s*(?:3|19c|19e|1ae|1cb|1ce|1d1|1dc):", line)))
sdk_reloc = run(str(objdump), "-r", str(lib))
for symbol, expect in (("tcpip_callback_wait", "lock_tcpip_core"), ("tcpip_thread", "lock_tcpip_core"),
                       ("dns_gethostbyname_addrtype", ".bss.dns_table"), ("sntp_dns_found", ".bss.sntp_servers"),
                       ("sntp_send_request", ".bss.sntp_pcb")):
    relocation = re.search(rf"RELOCATION RECORDS FOR \[\.literal\.{symbol}\]:\n(.*?)(?:\n\n|\Z)",
                           sdk_reloc, re.S)
    require(relocation and expect in relocation[1], (symbol, expect))
    print(f"\n{symbol} literals\n{relocation[1].strip()}")

worker_dis = run(str(objdump), "-drC", str(worker))
print("\nN-02 worker relocations")
for symbol in ("tcpip_callback_wait", "sntp_stop", "sntp_setserver", "sntp_set_sync_status", "configTime"):
    lines = [line.strip() for line in worker_dis.splitlines()
             if line.strip().endswith(symbol) and "R_XTENSA_" in line]
    require(lines, symbol)
    print("\n".join(lines))

print("PASS N-02 local Xtensa ABI and worker relocations")
