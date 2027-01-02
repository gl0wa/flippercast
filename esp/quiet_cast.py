"""Disable console diagnostics only in the pinned Cast sender translation unit."""
Import("env")


def quiet_sender(build, node):
    header = build.subst("$PROJECT_DIR/include/QuietCast.h")
    return build.Object(node, CXXFLAGS=build["CXXFLAGS"] + ["-include", header])


env.AddBuildMiddleware(quiet_sender, "*/esp32-cast/src/ESP32Cast.cpp")
