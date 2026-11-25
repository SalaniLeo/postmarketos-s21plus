"""Hardware-free regression tests for the sensor startup process checks."""
import importlib.util
from pathlib import Path
import unittest
from unittest.mock import Mock, patch


class ProcessStartupTests(unittest.TestCase):
    def setUp(self):
        path = Path(__file__).with_name('t2s-sensorhub-run.py')
        spec = importlib.util.spec_from_file_location('sensor_supervisor', path)
        self.supervisor = importlib.util.module_from_spec(spec)
        spec.loader.exec_module(self.supervisor)
        self.supervisor.PIDS['lhd'] = Mock()
        self.supervisor.PIDS['lhd'].read_text.return_value = '123\n'

    def test_launcher_arguments_do_not_prove_daemon_started(self):
        # Both launchers already contain the final daemon path in argv.
        argv = b'chroot\0/opt/t2s-android\0/system/bin/linker64\0/vendor/bin/hw/lhd\0'
        with patch.object(Path, 'read_bytes', return_value=argv), \
                patch.object(self.supervisor.os, 'kill') as kill:
            for executable in ('/usr/bin/env', '/usr/sbin/chroot'):
                with self.subTest(executable=executable), \
                        patch.object(Path, 'readlink', return_value=Path(executable)):
                    self.assertIsNone(self.supervisor.pid_for('lhd'))
            kill.assert_not_called()

    def test_final_android_loader_is_adopted(self):
        with patch.object(Path, 'readlink', return_value=Path('/opt/t2s-android/system/bin/linker64')), \
                patch.object(Path, 'read_bytes', return_value=b'/system/bin/linker64\0/vendor/bin/hw/lhd\0'), \
                patch.object(self.supervisor.os, 'kill'):
            self.assertEqual(self.supervisor.pid_for('lhd'), 123)

    def test_disappearing_daemon_is_not_adopted(self):
        with patch.object(Path, 'readlink', side_effect=FileNotFoundError):
            self.assertIsNone(self.supervisor.pid_for('lhd'))

    def test_pending_child_does_not_spawn_duplicate(self):
        child = Mock(pid=456)
        child.poll.return_value = None
        self.supervisor.CHILDREN['tablet'] = child
        with patch.object(Path, 'read_bytes', side_effect=FileNotFoundError), \
                patch.object(self.supervisor.subprocess, 'Popen') as popen:
            self.assertEqual(self.supervisor.pid_for('tablet'), 456)
            self.supervisor.start('tablet')
            popen.assert_not_called()

    def test_exited_child_is_removed(self):
        child = Mock()
        child.poll.return_value = 0
        self.supervisor.CHILDREN['tablet'] = child
        with patch.object(Path, 'read_text', side_effect=FileNotFoundError):
            self.assertIsNone(self.supervisor.pid_for('tablet'))
        self.assertNotIn('tablet', self.supervisor.CHILDREN)

    def test_launcher_transition_is_retried(self):
        with patch.object(self.supervisor, 'pid_for', side_effect=[None, None, None, 123]), \
                patch.object(self.supervisor, 'run'), \
                patch.object(self.supervisor.time, 'sleep') as sleep:
            self.supervisor.start('lhd')
            self.assertEqual(sleep.call_count, 2)


if __name__ == '__main__':
    unittest.main()
