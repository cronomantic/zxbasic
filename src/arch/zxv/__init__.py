# --------------------------------------------------------------------
# SPDX-License-Identifier: AGPL-3.0-or-later
# © Copyright 2008-2024 José Manuel Rodríguez de la Rosa and contributors.
# See the file CONTRIBUTORS.md for copyright details.
# See https://www.gnu.org/licenses/agpl-3.0.html for details.
# --------------------------------------------------------------------

"""ZX-V: a 32-bit RISC-V machine with a ZX Spectrum style BASIC.

Pointers are 32 bits and floats are IEEE doubles. Addresses below 65536
are emulated by the runtime as the ZX Spectrum memory map (screen,
attributes and system variables), as the ZX-V BASIC does.
"""

import src.api.global_
from src.api.config import OPTIONS
from src.api.constants import TYPE
from src.api.options import Action
from src.arch.z80 import beep
from src.arch.zxv import backend
from src.arch.zxv.driver import CODE_BANKS, EMBED, LOADING_SCREEN, STACK, finish, reset_code_banks
from src.arch.zxv.translator import FunctionTranslator, Translator, VarTranslator

__all__ = (
    "FunctionTranslator",
    "Translator",
    "VarTranslator",
    "add_arguments",
    "backend",
    "beep",
    "finish",
    "set_options",
    "setup",
)


def add_arguments(parser) -> None:
    """The command line options of this arch (zxbc --arch=zxv)"""
    group = parser.add_argument_group("zxv target")
    group.add_argument(
        "--loading-screen",
        type=str,
        metavar="FILE",
        help="Loading screen of the .zxv: a PNG (256x192, 512x384, or the frame with the border, 320x240 or "
        "640x480) or a .gfx with a screen",
    )
    OPTIONS(Action.ADD_IF_NOT_DEFINED, name=LOADING_SCREEN, type=str, ignore_none=True)
    group.add_argument(
        "--embed",
        type=str,
        metavar="FILE",
        action="append",
        default=[],
        help="Puts FILE inside the .zxv (it can be repeated): LOAD, VERIFY, MUSICLOAD, SFXLOAD and SAMPLELOAD use it "
        "when there is "
        "no file with its name in the current folder, so the program works alone, from ROM: too",
    )
    OPTIONS(Action.ADD_IF_NOT_DEFINED, name=EMBED, type=list, default=[])
    group.add_argument(
        "--code-bank",
        type=str,
        metavar="NAME[@REGION]=FILE",
        action="append",
        default=[],
        help="Puts the SUBs and FUNCTIONs of FILE (the main file or an #include) in a code bank (it can be "
        "repeated): they are loaded from the .zxv when they are called, in a region of the memory (0 to 7, 0 "
        "by default) that the banks of that region share. Needs a ZX-V ROM with banks (spec 0.2)",
    )
    OPTIONS(Action.ADD_IF_NOT_DEFINED, name=CODE_BANKS, type=list, default=[])
    group.add_argument(
        "--stack",
        type=int,
        metavar="BYTES",
        help="What the heap (strings, arrays, sprites, music...) leaves for the stack at the end of the memory: "
        "32768 by default. Less stack is more heap, for a program that stops with 4 Out of memory and does not "
        "go deep in calls (from 6144 to 196608)",
    )
    OPTIONS(Action.ADD_IF_NOT_DEFINED, name=STACK, type=int, ignore_none=True)


def set_options(options) -> None:
    OPTIONS[LOADING_SCREEN] = options.loading_screen
    OPTIONS[EMBED] = list(options.embed or [])
    OPTIONS[CODE_BANKS] = list(getattr(options, "code_bank", None) or [])
    OPTIONS[STACK] = getattr(options, "stack", None)
    reset_code_banks()


def setup() -> None:
    """Arch initialization (called each time this arch is selected)"""
    TYPE.set_type_size(TYPE.float, 8)  # IEEE double
    TYPE.set_type_size(TYPE.string, 4)  # 32-bit pointer
    src.api.global_.PARAM_ALIGN = 4  # Every parameter takes a word (doubles, two)
    src.api.global_.LOCAL_ALIGN = 4  # RISC-V does not allow misaligned accesses
    src.api.global_.BOUND_TYPE = TYPE.uinteger
    src.api.global_.SIZE_TYPE = TYPE.ubyte
    src.api.global_.PTR_TYPE = TYPE.ulong
    src.api.global_.STR_INDEX_TYPE = TYPE.uinteger
    src.api.global_.MIN_STRSLICE_IDX = 0
    src.api.global_.MAX_STRSLICE_IDX = 65534
    src.api.global_.NULL_STRING_ASM = "\nli a0, 0\n"
    src.api.global_.ASM_RETURNS_VALUE = True  # The result is in a0


backend.Backend()
