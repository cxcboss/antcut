"""Platform-neutral negative controls. These tests never imply an executed Windows app."""
from pathlib import Path
from tempfile import TemporaryDirectory
import importlib.util
import struct
import unittest
import xml.etree.ElementTree as ET

spec = importlib.util.spec_from_file_location("antcut_win_proof", Path(__file__).with_name("proof.py"))
proof = importlib.util.module_from_spec(spec)
spec.loader.exec_module(proof)


class Controls(unittest.TestCase):
    def setUp(self):
        self.tmp=TemporaryDirectory()
        self.addCleanup(self.tmp.cleanup)
        d=Path(self.tmp.name); self.exe=d/"AntCut.exe";self.m=d/"AntCut.map";self.xml=d/"ctest.xml"
        self.symbol="antcut_new_overlap_v1"; self.crate="antcut_gap_kernel"
        self.pe=bytearray(2048);self.pe[:2]=b"MZ";struct.pack_into("<I",self.pe,60,128)
        o=128;self.pe[o:o+4]=b"PE\0\0";struct.pack_into("<HHI",self.pe,o+4,0x8664,1,123)
        struct.pack_into("<H",self.pe,o+20,240);opt=o+24;struct.pack_into("<H",self.pe,opt,0x20b)
        struct.pack_into("<Q",self.pe,opt+24,0x140000000);self.sec=opt+240
        struct.pack_into("<IIII",self.pe,self.sec+8,128,0x1000,512,1024)
        struct.pack_into("<I",self.pe,self.sec+36,0x60000020);self.pe[1040:1048]=b"testcode"
        self.line="0001:00000010 antcut_new_overlap_v1 0000000140001010 f antcut_gap_kernel:kernel.obj"
        self.header=" AntCut\n Timestamp is 0000007b\n Preferred load address is 0000000140000000\n"
        self.names="replay_store_test replay_batch_test timeline_gap_parity diagnostics_test release_update_test windows_media home_workflow beat_draft request_intent transcription_test finish_tools source_analysis audio_library_test mimo_style_plan mimo_style_verify motion_flow native_export_location_actual fullscreen_shared_chrome_ui native_douyin_pixels_ui".split()
        self.outputs = {
            "native_export_location_actual": "Location regression: source control, previews, full/range AV and caption passed",
            "fullscreen_shared_chrome_ui": ("PASS   : suite::FullscreenSharedChrome::test_editorPausedTimecodeContract()\n"
                                            "PASS   : suite::FullscreenSharedChrome::test_fullscreenActualInputAndSharedStates()"),
            "native_douyin_pixels_ui": "PASS   : suite::Phone::test_actualPortraitAndLandscapeGrid()",
        }

    def runmap(self):
        self.exe.write_bytes(self.pe);self.m.write_text(self.header+self.line+"\n")
        return proof.check_pe_map(self.exe,self.m,self.symbol,self.crate)

    def test_msvc_public_rva(self):self.assertEqual(self.runmap()["rva"],"0x1010")
    def test_lld_public_rva(self):
        self.line=self.line.replace(" f "," ");self.assertEqual(self.runmap()["rva"],"0x1010")
    def test_rust_codegen_object(self):
        self.line=self.line.replace("antcut_gap_kernel:kernel.obj","D:/build/Rust/antcut_gap_kernel.lib:code-123.fn.rcgu.o")
        self.assertEqual(self.runmap()["rva"],"0x1010")
    def test_not_pe(self):
        self.pe[0]=0
        with self.assertRaises(ValueError):self.runmap()
    def test_arm_not_x64(self):
        struct.pack_into("<H",self.pe,132,0xaa64)
        with self.assertRaises(ValueError):self.runmap()
    def test_no_symbol(self):
        self.line=self.line.replace(self.symbol,"unrelated")
        with self.assertRaises(ValueError):self.runmap()
    def test_wrong_archive(self):
        self.line=self.line.replace(self.crate,"other")
        with self.assertRaises(ValueError):self.runmap()
    def test_archive_substring_impostor(self):
        self.line=self.line.replace(self.crate,self.crate+"_OLD")
        with self.assertRaises(ValueError):self.runmap()
    def test_ambiguous_symbol(self):
        self.line+="\n"+self.line
        with self.assertRaises(ValueError):self.runmap()
    def test_wrong_image(self):
        self.header=self.header.replace("AntCut","AntAssistant")
        with self.assertRaises(ValueError):self.runmap()
    def test_wrong_timestamp(self):
        self.header=self.header.replace("007b","007c")
        with self.assertRaises(ValueError):self.runmap()
    def test_wrong_image_base(self):
        self.header=self.header.replace("140000000","340000000")
        with self.assertRaises(ValueError):self.runmap()
    def test_rva_outside_file(self):
        self.line=self.line.replace("140001010","140003010")
        with self.assertRaises(ValueError):self.runmap()
    def test_non_executable_data(self):
        struct.pack_into("<I",self.pe,self.sec+36,0x40000040)
        with self.assertRaises(ValueError):self.runmap()
    def test_empty_code(self):
        self.pe[1040:1048]=bytes(8)
        with self.assertRaises(ValueError):self.runmap()
    def report(self, skips=(), fails=(), statuses=None):
        root=ET.Element("testsuite")
        for n in self.names:
            c=ET.SubElement(root,"testcase",name=n,status=(statuses or {}).get(n, "run"))
            if n in self.outputs:ET.SubElement(c,"system-out").text=self.outputs[n]
            if n in skips:ET.SubElement(c,"skipped")
            if n in fails:ET.SubElement(c,"failure")
        ET.ElementTree(root).write(self.xml);return proof.junit(self.xml)
    def test_complete_report(self):self.assertEqual(self.report()["passed"],len(self.names))
    def test_motion_deferred(self):self.assertEqual(self.report(["motion_flow"])["deferredToPackage"],["motion_flow"])
    def test_hidden_skip(self):
        with self.assertRaises(ValueError):self.report(["windows_media"])
    def test_hidden_failure(self):
        with self.assertRaises(ValueError):self.report(fails=["replay_store_test"])
    def test_missing_timeline(self):
        self.names.remove("timeline_gap_parity")
        with self.assertRaises(ValueError):self.report()
    def test_duplicate_report(self):
        self.names.append("windows_media")
        with self.assertRaises(ValueError):self.report()
    def test_required_media_journeys(self):
        for n, output in self.outputs.copy().items():
            with self.subTest(name=n):
                self.names.remove(n)
                with self.assertRaises(ValueError):self.report()
                self.names.append(n)
                with self.assertRaises(ValueError):self.report(skips=[n])
                with self.assertRaises(ValueError):self.report(statuses={n:"fail"})
                with self.assertRaises(ValueError):self.report(statuses={n:""})
                del self.outputs[n]
                with self.assertRaises(ValueError):self.report()
                self.outputs[n]=output
        name="fullscreen_shared_chrome_ui"
        for line in (0, 1):
            lines=self.outputs[name].splitlines()
            lines[line]=lines[line].replace("PASS","SKIP")
            old=self.outputs[name]
            self.outputs[name]="\n".join(lines)
            with self.assertRaises(ValueError):self.report()
            self.outputs[name]=old
    def test_platform_guard(self):
        import sys
        if sys.platform=="win32":self.skipTest("Host-specific refusal")
        with self.assertRaisesRegex(ValueError,"Windows GitHub runner"):proof.main()


if __name__=="__main__": unittest.main(verbosity=2)
