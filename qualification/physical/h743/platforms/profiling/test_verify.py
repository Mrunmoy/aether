# SPDX-License-Identifier: MIT
import importlib.util
from pathlib import Path
import unittest

spec = importlib.util.spec_from_file_location('profile_verify', Path(__file__).with_name('verify.py'))
module = importlib.util.module_from_spec(spec)
spec.loader.exec_module(module)

RECORD = ('H743_CPU_PROFILE method=threadx_native_idle_and_isr elapsed_us=10000000 ticks=10000 '
          'idle_us=8500000 isr_us=100000 native_load_permille=-1 valid=1 timer_psc=63 '
          'timer_dier=0 sleep_clock=1 idle_us_available=1 isr_us_available=1 nonidle_ppm=150000 '
          'read_pairs=32 read_min_us=0 read_max_us=1 '
          'rcc_cr=5 rcc_cfgr=0 rcc_d1cfgr=0 rcc_d2cfgr=0 '
          'timer_cr1=1 timer_smcr=0 timer_arr=4294967295 timer_enabled=1 scb_scr=0')

class VerifierTests(unittest.TestCase):
    def test_counter_arithmetic_and_host_boundary(self):
        self.assertEqual(module.verify(RECORD, 10.01)['nonidle_ppm'], 150000)

    def test_failures(self):
        for old, new in [('valid=1', 'valid=0'), ('ticks=10000', 'ticks=9000'),
                         ('timer_dier=0', 'timer_dier=1'), ('sleep_clock=1', 'sleep_clock=0'),
                         ('nonidle_ppm=150000', 'nonidle_ppm=100'),
                         ('isr_us=100000', 'isr_us=2000000'),
                         ('rcc_cr=5', 'rcc_cr=13'), ('rcc_cfgr=0','rcc_cfgr=8'),
                         ('rcc_d1cfgr=0','rcc_d1cfgr=8'), ('rcc_d2cfgr=0','rcc_d2cfgr=64'),
                         ('timer_cr1=1','timer_cr1=17'), ('timer_smcr=0','timer_smcr=1'),
                         ('timer_arr=4294967295','timer_arr=65535'),
                         ('idle_us_available=1', 'idle_us_available=0')]:
            with self.subTest(new=new), self.assertRaises(ValueError):
                module.verify(RECORD.replace(old, new))
        for host in [11, float('nan'), float('inf'), -float('inf'), 0]:
            with self.subTest(host=host), self.assertRaises(ValueError):
                module.verify(RECORD, host)
        with self.assertRaises(ValueError):
            module.verify(RECORD + '\n' + RECORD)

    def test_native_zephyr_resolution(self):
        value = RECORD.replace('threadx_native_idle_and_isr', 'zephyr_native_idle_hook_permille')
        for old, new in [('idle_us=8500000','idle_us=0'), ('isr_us=100000','isr_us=0'),
                         ('idle_us_available=1','idle_us_available=0'),
                         ('isr_us_available=1','isr_us_available=0'),
                         ('native_load_permille=-1','native_load_permille=150')]:
            value = value.replace(old, new)
        self.assertEqual(module.verify(value)['nonidle_ppm'], 150000)
        for old, new in [('native_load_permille=150','native_load_permille=-5'),
                         ('idle_us=0','idle_us=1'), ('isr_us=0','isr_us=1')]:
            with self.subTest(new=new), self.assertRaises(ValueError):
                module.verify(value.replace(old, new))

if __name__ == '__main__':
    unittest.main()
