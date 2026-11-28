import os


def is_active():
    return True


def get_name():
    return "Switch2"


def can_build():
    devkitpro = os.environ.get("DEVKITPRO", "/opt/devkitpro")
    required = [
        "devkitA64/bin/aarch64-none-elf-gcc",
        "libounce/include/switch.h",
        "libounce/switch.specs",
        "portlibs/switch2/include/vulkan/vulkan.h",
        "tools/bin/elf2nro",
    ]
    for path in required:
        if not os.path.exists(os.path.join(devkitpro, path)):
            return False
    return True


def get_opts():
    return []


def get_flags():
    return {
        "arch": "arm64",
        "supported": ["mono"],
    }


def configure(env):
    devkitpro = os.environ.get("DEVKITPRO", "/opt/devkitpro")
    env["CC"] = "aarch64-none-elf-gcc"
    env["CXX"] = "aarch64-none-elf-g++"
    env["LD"] = "aarch64-none-elf-g++"
    env["AR"] = "aarch64-none-elf-ar"
    env["RANLIB"] = "aarch64-none-elf-ranlib"
    env["ENV"]["DEVKITPRO"] = devkitpro
    env["ENV"]["PATH"] = ":".join([
        devkitpro + "/portlibs/switch2/bin",
        devkitpro + "/devkitA64/bin",
        devkitpro + "/tools/bin",
        os.environ["PATH"],
    ])
    os.environ["PATH"] = env["ENV"]["PATH"]

    arch = ["-mcpu=cortex-a78c+crypto", "-mtp=soft", "-fPIE"]
    env.Prepend(CCFLAGS=arch + ["-ffunction-sections", "-fdata-sections", "-flax-vector-conversions", "-pipe"])
    env.Prepend(LINKFLAGS=arch + [
        "-specs=" + devkitpro + "/libounce/switch.specs",
        "-Wl,--gc-sections",
        "-Wl,--eh-frame-hdr",
        "-Wl,--wrap=__libnx_exception_entry",
        "-pipe",
    ])
    env.Prepend(CPPPATH=[
        devkitpro + "/portlibs/switch2/include",
        devkitpro + "/libounce/include",
    ])
    env.Append(CPPPATH=["#platform/switch2", "#platform/switch2/include", "#drivers/audren", "#thirdparty/libogg", "#thirdparty/libvorbis"])
    env.Append(CPPDEFINES=[
        "__SWITCH__",
        "__SWITCH2__",
        "SWITCH2_ENABLED",
        "HORIZON_ENABLED",
        "UNIX_ENABLED",
        "__UNIX__",
        "LIBC_FILEIO_ENABLED",
        "UNIX_SOCKET_UNAVAILABLE",
        "PTHREAD_ENABLED",
        "PTHREAD_NO_RENAME",
        "VULKAN_ENABLED",
        "RD_ENABLED",
        "JPH_PLATFORM_LINUX",
        ("_FILE_OFFSET_BITS", 64),
    ])
    env.Append(LIBPATH=[
        devkitpro + "/portlibs/switch2/lib",
        devkitpro + "/portlibs/switch/lib",
        devkitpro + "/libounce/lib",
    ])
    env.Append(LIBS=["vulkan", "kaihen", "nx", "z", "m"])
    env["bits"] = "64"
    env["vulkan"] = True
    env["opengl3"] = False
    env["use_volk"] = False
    env["builtin_pcre2_with_jit"] = False
    env["lto"] = "none"
    env.Prepend(CPPPATH=["#platform/switch2/include"])

    root = os.environ.get("STS2_ROOT", "/work")
    spine = root + "/work/spine-runtimes/spine-godot/bin/switch2/libspine_godot.switch2.template_release.arm64.a"
    godot_cpp = root + "/work/godot-cpp/bin/libgodot-cpp.switch2.template_release.arm64.a"
    env.Prepend(LIBS=[env.File(spine), env.File(godot_cpp)])
    env.Append(CPPDEFINES=["STS2_SPINE_ENABLED"])

    if env.get("module_mono_enabled", False):
        build = os.path.join(root, "build/coreclr-switch2")
        env.Append(CPPPATH=[build + "/libs-native/Common", root + "/work/dotnet-runtime/src/native"])
        coreclr = os.path.join(build, "dlls/mscoree/coreclr/libcoreclr_static.a")
        runtime_libs = [
            os.path.join(build, "pal/src/libcoreclrpal.a"),
            os.path.join(build, "nativeresources/libnativeresourcestring.a"),
            os.path.join(build, "minipal/Unix/libcoreclrminipal.a"),
            os.path.join(build, "gc/unix/libgc_pal.a"),
            os.path.join(build, "libs-native/System.Globalization.Native/libSystem.Globalization.Native.a"),
            os.path.join(build, "libs-native/System.IO.Compression.Native/libSystem.IO.Compression.Native.a"),
            os.path.join(build, "pal/src/eventprovider/dummyprovider/libeventprovider.a"),
            os.path.join(build, "palrt/libpalrt.a"),
        ]
        env.Prepend(LIBS=[env.File(coreclr)] + [env.File(path) for path in runtime_libs] + [
            env.File(path) for path in runtime_libs
        ])
        env.Append(CPPDEFINES=["CORECLR_STATIC"])
