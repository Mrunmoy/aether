import tempfile
import unittest
from pathlib import Path
from verify_combined import verify
VALID='''H743_TERMINAL rounds=2 client_steps=14 server_steps=18 submitted=8 responded=4 cancelled=2 expired=2 reclaims=4 resources_registered=4 deliveries=6 payload_checks=6
H743_COMBINED irq_callbacks=6 timer_callbacks=6 work_cancelled=1 dispatches=32 reservation_cancels=2 buffer_full=2 zero_copy_reclaims=2
AETHER H743 TERMINAL PASS
'''
class VerificationTests(unittest.TestCase):
    def check(self, text):
        with tempfile.TemporaryDirectory() as directory:
            (Path(directory)/'uart.bin').write_text(text)
            return verify(directory)
    def test_complete_accounting(self): self.assertEqual(self.check(VALID)['dispatches'],32)
    def test_missing_combined_terminal(self):
        with self.assertRaises(AssertionError):self.check(VALID.replace('H743_COMBINED','IGNORED'))
    def test_duplicate_terminal(self):
        with self.assertRaises(AssertionError):self.check(VALID+VALID)
    def test_lost_dispatch(self):
        with self.assertRaises(AssertionError):self.check(VALID.replace('dispatches=32','dispatches=31'))
    def test_leaked_buffer(self):
        with self.assertRaises(AssertionError):self.check(VALID.replace('zero_copy_reclaims=2','zero_copy_reclaims=1'))
    def test_absent_interrupt_dispatch(self):
        with self.assertRaises(AssertionError):self.check(VALID.replace('irq_callbacks=6','irq_callbacks=0'))
    def test_unaccounted_request(self):
        with self.assertRaises(AssertionError):self.check(VALID.replace('expired=2','expired=1'))
if __name__=='__main__':unittest.main()
