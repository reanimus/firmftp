"""Operator reports identify setup failures without copying server text."""
import ftplib
import json
import unittest
from unittest.mock import MagicMock, patch

from compatibility_extras_client import check


class ClientReportingTests(unittest.TestCase):
    def test_structured_storage_failure_is_recorded_without_arbitrary_text(self):
        for reply, expected in (
            ('451 Filesystem failure (operation 14, result 17)',True),
            ('451 Filesystem failure: Could not delete file (operation 14, result 17)',True),
            ('451 Filesystem failure (operation 14, result 17) private-path',False),
        ):
            ftp=MagicMock();ftp.__enter__.return_value=ftp;ftp.__exit__.return_value=False
            ftp.sendcmd.return_value='211-Features\n MFMT\n211 End'
            ftp.mkd.side_effect=ftplib.error_temp(reply)
            with patch('compatibility_extras_client.ftplib.FTP',return_value=ftp):
                result=check('192.0.2.1',2121,'user','password')
            self.assertEqual('filesystem_result' in result,expected)
            if expected:
                self.assertEqual(result['filesystem_result'],17)
                self.assertEqual(result['filesystem_operation'],14)
            self.assertNotIn('private-path',json.dumps(result))

    def test_setup_failures_identify_stage_and_numeric_reply_only(self):
        for method, stage, code in (
            ('connect', 'connect', 421),
            ('login', 'login', 430),
            ('sendcmd', 'feature discovery', 450),
            ('mkd', 'create test directory', 451),
        ):
            with self.subTest(stage=stage):
                ftp=MagicMock()
                ftp.__enter__.return_value=ftp
                ftp.__exit__.return_value=False
                ftp.sendcmd.return_value='211-Features\n MFMT\n211 End'
                getattr(ftp,method).side_effect=ftplib.error_temp(
                    str(code)+' private-password /private-path 192.0.2.1')
                with patch('compatibility_extras_client.ftplib.FTP',return_value=ftp):
                    result=check('192.0.2.1',2121,'private-user','private-password')
                self.assertEqual(result['result'],'FAIL')
                self.assertEqual(result['failed_stage'],stage)
                self.assertEqual(result['ftp_reply_code'],code)
                self.assertEqual(result['checks'],{})
                for secret in ('private-password','private-path','private-user','192.0.2.1'):
                    self.assertNotIn(secret,json.dumps(result))

    def test_non_protocol_error_has_no_invented_reply_code(self):
        with patch('compatibility_extras_client.ftplib.FTP',side_effect=TimeoutError('private text')):
            result=check('192.0.2.1',2121,'user','password')
        self.assertEqual(result['exception_type'],'TimeoutError')
        self.assertNotIn('ftp_reply_code',result)
        self.assertNotIn('private text',json.dumps(result))
