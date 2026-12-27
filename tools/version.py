# PlatformIO script: tells HX_ESPNOW_RC_Version.cpp which commit is being built
import os
import re
import subprocess

Import("env")  # noqa: F821

ROOT = os.path.abspath(os.path.join(env.subst("$PROJECT_DIR"), "..", ".."))  # noqa: F821


def git(*args):
    return subprocess.run(["git", "-C", ROOT, *args], stdout=subprocess.PIPE, stderr=subprocess.DEVNULL,
                          universal_newlines=True, check=True).stdout.strip()


def suffix():
    with open(os.path.join(ROOT, "lib", "hx_espnow_rc", "HX_ESPNOW_RC_Version.h")) as f:
        version = re.search(r'#define HXRC_VERSION "([^"]+)"', f.read()).group(1)
    try:
        # sources without .git inside of another repository
        if os.path.normcase(os.path.realpath(git("rev-parse", "--show-toplevel"))) != os.path.normcase(os.path.realpath(ROOT)):
            return version, "-source"
        dirty = "-dirty" if git("status", "--porcelain", "--untracked-files=no") else ""
        commit = "g" + git("rev-parse", "--short=7", "HEAD")
    except (OSError, subprocess.CalledProcessError):
        return version, "-source"
    try:
        count = git("rev-list", "--count", "refs/tags/v" + version + "..HEAD")
    except subprocess.CalledProcessError:
        return version, "-dev-" + commit + dirty
    return version, ("" if count == "0" else "-" + count + "-" + commit) + dirty


version, version_suffix = suffix()
print("Version: " + version + version_suffix)


def add_suffix(env, node):
    return env.Object(node, CPPDEFINES=list(env["CPPDEFINES"]) + [("HXRC_VERSION_SUFFIX", env.StringifyMacro(version_suffix))])


env.AddBuildMiddleware(add_suffix, "*HX_ESPNOW_RC_Version.cpp")  # noqa: F821
