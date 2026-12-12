#!/usr/bin/env python3
"""Pure host tests of modem-control intent; no device descriptors opened."""
import termios
import unittest
from unittest.mock import patch
import driver


class Controls(unittest.TestCase):
    def test_asserts_and_observes_dtr(self):
        calls = []
        def ioctl(fd, operation, buffer, *arguments):
            calls.append((fd, operation, buffer[0]))
            if operation == termios.TIOCMGET:
                buffer[0] = termios.TIOCM_DTR
            return 0
        with patch.object(driver.fcntl, 'ioctl', side_effect=ioctl):
            self.assertTrue(driver.assert_dtr(123))
        self.assertEqual(calls, [(123, termios.TIOCMBIS, termios.TIOCM_DTR),
                                 (123, termios.TIOCMGET, 0)])

    def test_rejects_unasserted_dtr(self):
        with patch.object(driver.fcntl, 'ioctl', return_value=0):
            with self.assertRaisesRegex(RuntimeError, 'DTR did not assert'):
                driver.assert_dtr(123)

    def test_propagates_unsupported_modem_control(self):
        with patch.object(driver.fcntl, 'ioctl', side_effect=OSError('unsupported')):
            with self.assertRaises(OSError):
                driver.assert_dtr(123)

    def test_rejects_console_prefix_without_reading_more(self):
        link = object.__new__(driver.Link)
        link.buffer = bytearray(b'AETHER H743 OLD CONSOLE LINE\r\n'.ljust(32, b' '))
        with self.assertRaisesRegex(ValueError, 'non-envelope'):
            link.frame()


if __name__ == '__main__':
    unittest.main()
