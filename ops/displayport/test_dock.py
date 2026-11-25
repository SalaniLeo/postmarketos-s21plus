"""No-hardware tests of connection, lock, retry and process ownership rules."""
import importlib.util
from pathlib import Path
import unittest
from unittest.mock import Mock, patch

spec = importlib.util.spec_from_file_location('dock_controller', Path(__file__).with_name('dock-controller.py'))
dock = importlib.util.module_from_spec(spec)
spec.loader.exec_module(dock)


class DockTests(unittest.TestCase):
    def setUp(self):
        self.controller = object.__new__(dock.Dock)
        self.controller.child = None
        self.controller.previous = True
        self.controller.attempts = 0
        self.controller.next_retry = 0
        self.controller.unlocked = Mock(return_value=True)

    def test_disconnect_stops_adopted_session(self):
        self.controller.stop_session = Mock()
        with patch.object(dock, 'connected', return_value=False), patch.object(dock, 'session_pid', return_value=123):
            self.controller.tick()
        self.controller.stop_session.assert_called_once()

    def test_locked_session_does_not_start(self):
        self.controller.unlocked.return_value = False
        with patch.object(dock, 'connected', return_value=True), patch.object(dock, 'session_pid', return_value=None), \
                patch.object(dock.subprocess, 'Popen') as spawn:
            self.controller.tick()
            spawn.assert_not_called()

    def test_live_child_does_not_spawn_duplicate_before_pidfile(self):
        self.controller.child = Mock()
        self.controller.child.poll.return_value = None
        with patch.object(dock, 'connected', return_value=True), patch.object(dock, 'session_pid', return_value=None), \
                patch.object(dock.subprocess, 'Popen') as spawn:
            self.controller.tick()
            spawn.assert_not_called()

    def test_existing_session_is_adopted(self):
        with patch.object(dock, 'connected', return_value=True), patch.object(dock, 'session_pid', return_value=123), \
                patch.object(dock.subprocess, 'Popen') as spawn:
            self.controller.tick()
            spawn.assert_not_called()

    def test_connected_and_unlocked_starts_gpu_session(self):
        with patch.object(dock, 'connected', return_value=True), patch.object(dock, 'session_pid', return_value=None), \
                patch.object(dock.subprocess, 'Popen') as spawn:
            self.controller.tick()
            self.assertEqual(spawn.call_count, 1)
            self.assertEqual(spawn.call_args.kwargs['env']['T2S_DP_GPU_COPY'], '1')
            self.assertEqual(self.controller.attempts, 1)

    def test_retries_are_bounded(self):
        self.controller.attempts = 3
        with patch.object(dock, 'connected', return_value=True), patch.object(dock, 'session_pid', return_value=None), \
                patch.object(dock.subprocess, 'Popen') as spawn:
            self.controller.tick()
            spawn.assert_not_called()

    def test_reconnect_resets_retry_budget(self):
        self.controller.attempts = 3
        self.controller.previous = False
        with patch.object(dock, 'connected', return_value=True), patch.object(dock, 'session_pid', return_value=None), \
                patch.object(dock.subprocess, 'Popen') as spawn:
            self.controller.tick()
            self.assertEqual(spawn.call_count, 1)
            self.assertEqual(self.controller.attempts, 1)


if __name__ == '__main__':
    unittest.main()
