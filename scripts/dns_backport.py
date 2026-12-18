# The two C++ changes below come from Espressif's NetworkManager.cpp,
# Copyright 2023 Espressif Systems (Shanghai) CO LTD, Apache-2.0.
# See licenses/Apache-2.0.txt and docs/arduino-dns-backport.md.
from hashlib import sha256
from pathlib import Path


STOCK_SHA256 = "a4c0c9c35fa185884d5acbc3c9a3e029d0fb9e4bf824d313e81b5dd4c6d5328a"
FIXED_SHA256 = "4d5eca2f5d46ae63c05cf3b641950ab7f0584a009c6fc3f5a24b256ee158bc09"


def corrected_source(stock):
    if sha256(stock).hexdigest() != STOCK_SHA256:
        raise ValueError("E44: expected the stock Arduino 3.3.12 NetworkManager.cpp")
    fixed = stock.replace(
        b'#include "lwip/dns.h"\n',
        b'#include "lwip/dns.h"\n'
        b'#if CONFIG_LWIP_TCPIP_CORE_LOCKING\n'
        b'#include "lwip/priv/tcpip_priv.h"\n'
        b'#endif\n',
    ).replace(
        b'    dns_clear_cache();\n',
        b'#if CONFIG_LWIP_TCPIP_CORE_LOCKING\n'
        b'    bool locked = false;\n'
        b'    if (!sys_thread_tcpip(LWIP_CORE_LOCK_QUERY_HOLDER)) {\n'
        b'      LOCK_TCPIP_CORE();\n'
        b'      locked = true;\n'
        b'    }\n'
        b'#endif\n'
        b'    dns_clear_cache();\n'
        b'#if CONFIG_LWIP_TCPIP_CORE_LOCKING\n'
        b'    if (locked) {\n'
        b'      UNLOCK_TCPIP_CORE();\n'
        b'    }\n'
        b'#endif\n',
    )
    if sha256(fixed).hexdigest() != FIXED_SHA256:
        raise ValueError("E44: backport does not match Espressif's merged production file")
    return fixed


def register_backport(env):
    framework = Path(env.PioPlatform().get_package_dir("framework-arduinoespressif32"))
    original = (framework / "libraries/Network/src/NetworkManager.cpp").resolve()
    generated = Path(env.subst("$BUILD_DIR")) / "e44" / "NetworkManager.cpp"
    matched = False

    def substitute(build_env, node):
        nonlocal matched
        if Path(node.srcnode().get_abspath()).resolve() != original:
            return node
        fixed = corrected_source(original.read_bytes())
        generated.parent.mkdir(parents=True, exist_ok=True)
        if not generated.is_file() or generated.read_bytes() != fixed:
            generated.write_bytes(fixed)
        matched = True
        print(f"E44: using Espressif NetworkManager.cpp with SHA-256 {FIXED_SHA256}")
        # Let PlatformIO create the object: its Arduino library path may pass
        # this node through BuildSources rather than archive it directly.
        return build_env.File(str(generated))

    def require_backport(target, source, env):
        # custom_sdkconfig first links a dummy ESP-IDF app to produce SDK
        # libraries. The Network source substitution is for the final app.
        if env.get("ARDUINO_LIB_COMPILE_FLAG") == "Build":
            return
        if not matched:
            raise RuntimeError("E44: the corrected NetworkManager.cpp was not selected")

    env.AddBuildMiddleware(substitute, "*NetworkManager.cpp")
    env.AddPreAction("$BUILD_DIR/${PROGNAME}.elf", require_backport)


if __name__ == "SCons.Script":
    Import("env")  # noqa: F821
    register_backport(env)  # noqa: F821
