import tempfile
import unittest
from pathlib import Path
from verify_combined import verify
VALID='''H743_RECOVERY accepted=5 replied=2 cancelled=1 expired=1 transport_failed=1 collected=5 duplicate_takes_rejected=5 stale_responses_rejected=1 requests_drained=5 generations=2 fault_line=0 executor_callbacks=1 cycles=10
H743_TERMINAL rounds=2 client_steps=14 server_steps=18 submitted=8 responded=4 cancelled=2 expired=2 reclaims=4 resources_registered=4 deliveries=6 payload_checks=6 publications=4
H743_COMBINED irq_callbacks=6 timer_callbacks=6 work_cancelled=1 dispatches=32 reservation_cancels=2 buffer_full=2 zero_copy_reclaims=2 resource_full=2 typed_length_rejections=2 typed_decodes=6 typed_encode_bytes=128 typed_decode_bytes=348
AETHER H743 TERMINAL PASS
'''
VALID += 'H743_METRICS rpc_count=4 fanout_count=4 rpc_max_ticks=2 fanout_max_cycles=7\n'
for kind, size, total, populated in [('rpc_ticks',65,4,2),('fanout_both_cycles',33,2,3),('fanout_partial_cycles',33,2,3)]:
    VALID += ''.join(f'H743_HISTOGRAM kind={kind} bin={index} count={total if index == populated else 0}\n' for index in range(size))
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
    def test_missing_recovery(self):
        with self.assertRaises(AssertionError):self.check(VALID.replace('H743_RECOVERY','IGNORED'))
    def test_stale_response_accepted(self):
        with self.assertRaises(AssertionError):self.check(VALID.replace('stale_responses_rejected=1','stale_responses_rejected=0'))
    def test_failure_not_collected(self):
        with self.assertRaises(AssertionError):self.check(VALID.replace('transport_failed=1','transport_failed=0'))
    def test_missing_typed_decode(self):
        with self.assertRaises(AssertionError):self.check(VALID.replace('typed_decodes=6','typed_decodes=5'))
    def test_missing_resource_rejection(self):
        with self.assertRaises(AssertionError):self.check(VALID.replace('resource_full=2','resource_full=0'))
    def test_lost_histogram_sample(self):
        with self.assertRaises(AssertionError):self.check(VALID.replace('kind=rpc_ticks bin=2 count=4','kind=rpc_ticks bin=2 count=3'))
    def test_missing_histogram_bin(self):
        with self.assertRaises(AssertionError):self.check(VALID.replace('H743_HISTOGRAM kind=rpc_ticks bin=0 count=0','IGNORED'))
    def test_histogram_maximum_disagrees(self):
        with self.assertRaises(AssertionError):self.check(VALID.replace('rpc_max_ticks=2','rpc_max_ticks=8'))
    def test_response_category_mismatch(self):
        with self.assertRaises(AssertionError):self.check(VALID.replace('responded=4 cancelled=2','responded=5 cancelled=1'))
    def test_publication_count_mismatch(self):
        with self.assertRaises(AssertionError):self.check(VALID.replace('publications=4','publications=3'))
    def test_negative_maximum(self):
        with self.assertRaises(AssertionError):self.check(VALID.replace('rpc_max_ticks=2','rpc_max_ticks=-2'))
    def test_zero_duration_histograms(self):
        data=VALID.replace('rpc_max_ticks=2','rpc_max_ticks=0').replace('fanout_max_cycles=7','fanout_max_cycles=0')
        for kind, index, count in [('rpc_ticks',2,4),('fanout_both_cycles',3,2),('fanout_partial_cycles',3,2)]:
            data=data.replace(f'kind={kind} bin={index} count={count}',f'kind={kind} bin={index} count=0')
            data=data.replace(f'kind={kind} bin=0 count=0',f'kind={kind} bin=0 count={count}')
        self.assertEqual(self.check(data)['histograms']['rpc_ticks'][0],4)
    def test_duplicate_bin(self):
        with self.assertRaises(AssertionError):self.check(VALID+'H743_HISTOGRAM kind=rpc_ticks bin=0 count=0\n')
    def test_negative_bin_count(self):
        with self.assertRaises(AssertionError):self.check(VALID.replace('kind=rpc_ticks bin=0 count=0','kind=rpc_ticks bin=0 count=-1'))
    def test_out_of_range_bin(self):
        with self.assertRaises(AssertionError):self.check(VALID.replace('kind=rpc_ticks bin=64 count=0','kind=rpc_ticks bin=65 count=0'))
if __name__=='__main__':unittest.main()
