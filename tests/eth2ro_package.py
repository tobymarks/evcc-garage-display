import tempfile
import unittest
from pathlib import Path
import sys

sys.path.insert(0, str(Path(__file__).resolve().parents[1] / 'scripts'))
from package_eth2ro import flash_map, verify_factory


class BundleTests(unittest.TestCase):
    def test_derives_offsets_from_pio_log(self):
        log = '''random message
Creating binary "firmware.factory.bin" with:
    Offset   | File
 -  0x2000   | bootloader.bin
 -  0x9000   | partitions.bin
 -  0xe000   | boot_app0.bin
 -  0x20000  | firmware.bin
Successfully created combined binary image.
'''
        self.assertEqual(flash_map(log), [(0x2000, 'bootloader.bin'), (0x9000, 'partitions.bin'),
                                          (0xe000, 'boot_app0.bin'), (0x20000, 'firmware.bin')])
        for invalid in [log.replace('0x9000', '0x2000'), log.replace('partitions.bin', '../x'),
                        log.replace(' -  0xe000   | boot_app0.bin\n', ''),
                        log.replace('Successfully created', 'Failed to create'), log + log,
                        log.replace('Successfully', ' -  0x30000  | unexpected.bin\nSuccessfully')]:
            with self.assertRaises(ValueError):
                flash_map(invalid)

    def test_rejects_mismatch_and_preserves_gaps(self):
        with tempfile.TemporaryDirectory() as name:
            build = Path(name)
            (build / 'bootloader.bin').write_bytes(b'AB')
            (build / 'partitions.bin').write_bytes(b'C')
            (build / 'firmware.bin').write_bytes(b'EF')
            parts = [(0, 'bootloader.bin'), (4, 'partitions.bin'), (6, 'firmware.bin')]
            factory = b'AB\xff\xffC\xffEF'
            sources = {file: build / file for _, file in parts}
            verify_factory(sources, factory, parts)
            for broken in [b'AC\xff\xffC\xffEF', factory[:-1], b'AB\xff\xffC\x00EF']:
                with self.assertRaises(ValueError):
                    verify_factory(sources, broken, parts)


if __name__ == '__main__':
    unittest.main()
