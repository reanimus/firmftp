"""Full-size hardware probe parameters and private-output handling."""
import subprocess
import unittest
from unittest.mock import patch,Mock
import m4_client
class MtuProbe(unittest.TestCase):
    def test_full_size_and_bounded_private_output(self):
        for system,flag in [('Darwin','-s'),('Linux','-s'),('Windows','-l')]:
            with patch.object(m4_client.platform,'system',return_value=system), patch.object(m4_client.shutil,'which',return_value='/host/ping'), patch.object(m4_client.subprocess,'run',return_value=Mock(returncode=0)) as run:
                self.assertEqual(m4_client.mtu_probe('192.0.2.42'),'PASS')
                args=run.call_args.args[0]
                self.assertEqual(args[args.index(flag)+1],'1472')
                self.assertEqual(run.call_args.kwargs,{'stdout':subprocess.DEVNULL,'stderr':subprocess.DEVNULL,'timeout':12})
    def test_failure_is_never_a_pass_or_private_exception(self):
        with patch.object(m4_client.platform,'system',return_value='Darwin'), patch.object(m4_client.shutil,'which',return_value='/host/ping'):
            for error in [OSError('private-address'),subprocess.TimeoutExpired(['private-address'],12)]:
                with patch.object(m4_client.subprocess,'run',side_effect=error):self.assertEqual(m4_client.mtu_probe('192.0.2.42'),'ERROR')
            with patch.object(m4_client.subprocess,'run',return_value=Mock(returncode=1)):self.assertEqual(m4_client.mtu_probe('192.0.2.42'),'FAIL')
