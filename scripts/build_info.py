"""PlatformIO pre-build script: inject the git revision as APP_GIT_REV.

Adds ``-DAPP_GIT_REV="<short-sha>[-dirty]"`` to the build, so the firmware
reports exactly which commit it was built from (serial log, /api/info, UI).
"""

import subprocess

Import("env")  # noqa: F821  (provided by PlatformIO/SCons)


def git_revision() -> str:
    try:
        rev = subprocess.check_output(
            ["git", "describe", "--always", "--dirty", "--abbrev=7"],
            cwd=env.subst("$PROJECT_DIR"),  # noqa: F821
            stderr=subprocess.DEVNULL,
        )
        return rev.decode().strip() or "unknown"
    except (OSError, subprocess.CalledProcessError):
        return "unknown"


env.Append(CPPDEFINES=[("APP_GIT_REV", env.StringifyMacro(git_revision()))])  # noqa: F821
