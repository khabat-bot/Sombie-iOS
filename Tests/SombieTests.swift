import XCTest

final class SombieTests: XCTestCase {
    func _run(_ fn: () -> Int32, name: String) {
        let rc = fn()
        if rc != 0 {
            var buf = [CChar](repeating: 0, count: 1024)
            buf.withUnsafeMutableBufferPointer { p in
                _ = sombie_test_last_failure(p.baseAddress, Int32(p.count))
            }
            XCTFail("\(name) failed (rc=\(rc)): \(String(cString: buf))")
        }
    }

    func testShimTables() { _run(sombie_test_shim_tables, name: "shim tables") }
    func testElfLoader() { _run(sombie_test_elf_loader, name: "elf loader") }
    func testJniTable() { _run(sombie_test_jni_table, name: "jni table") }
    func testPthreadAndErrno() { _run(sombie_test_pthread_and_errno, name: "pthread/errno") }
    func testZipImport() { _run(sombie_test_zip_import, name: "zip import") }
    func testExecProbe() { _run(sombie_test_exec_probe, name: "exec probe") }
    func testJit26() { _run(sombie_test_jit26, name: "jit26") }
}
