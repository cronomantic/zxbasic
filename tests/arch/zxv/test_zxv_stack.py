# --------------------------------------------------------------------
# SPDX-License-Identifier: AGPL-3.0-or-later
# © Copyright 2008-2024 José Manuel Rodríguez de la Rosa and contributors.
# See the file CONTRIBUTORS.md for copyright details.
# See https://www.gnu.org/licenses/agpl-3.0.html for details.
# --------------------------------------------------------------------

"""zxbc --stack for the zxv target (ZX-V D230): the option and its limits (tests/zxv/stack.bas runs it)"""

import pytest

from src.api import global_ as gl
from src.arch.zxv import driver
from src.zxbc import args_parser


@pytest.fixture(autouse=True)
def no_errors():
    gl.has_errors = 0
    yield
    gl.has_errors = 0


def test_option_only_for_zxv():
    options = args_parser.parser("zxv").parse_args(["--arch", "zxv", "--stack", "8192", "x.bas"])
    assert options.stack == 8192
    assert args_parser.parser("zxv").parse_args(["--arch", "zxv", "x.bas"]).stack is None
    with pytest.raises(SystemExit):
        args_parser.parser("zx48k").parse_args(["--stack", "8192", "x.bas"])


def test_values():
    assert driver.stack_option(None) is None
    assert driver.stack_option(8192) == 8192
    assert driver.stack_option(8193) == 8200  # 8-aligned, as the heap
    assert driver.stack_option(driver.STACK_MIN) == driver.STACK_MIN
    assert not gl.has_errors


@pytest.mark.parametrize("value", [0, 1024, driver.STACK_MIN - 1, driver.STACK_MAX + 1])
def test_out_of_range(value):
    assert driver.stack_option(value) == -1
    assert gl.has_errors
