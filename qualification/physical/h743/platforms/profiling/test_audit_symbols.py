# SPDX-License-Identifier: MIT
import importlib.util
from pathlib import Path
import unittest
spec = importlib.util.spec_from_file_location('symbols', Path(__file__).with_name('audit_symbols.py'))
module = importlib.util.module_from_spec(spec)
spec.loader.exec_module(module)

class SymbolTests(unittest.TestCase):
    def test_forbidden(self):
        for name in ['malloc', '_malloc_r', '_calloc_r', '_realloc_r', '_free_r', '_sbrk',
                     '_sbrk_r', '_Znwj', '_Znaj', '_ZdlPv', '__cxa_throw',
                     '__gxx_personality_v0', '_Unwind_Resume', '__aeabi_unwind_cpp_pr0',
                     '__atomic_load_8', '__sync_fetch_and_add_4', '_snprintf_r',
                     '_ZSt20__throw_length_errorPKc']:
            with self.subTest(name=name): self.assertTrue(module.forbidden(name))
    def test_allowed(self):
        for name in ['__wrap_malloc', 'h743_profile_report', '__aeabi_uldivmod', 'memcpy']:
            with self.subTest(name=name): self.assertFalse(module.forbidden(name))
