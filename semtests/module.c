/* Test-only PE companion. The analyzer must never execute the file. */
__declspec(dllexport) int dsvm_fixture(void) { return 17; }
