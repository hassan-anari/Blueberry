/* B-UI: planted-DLL probe for test_ui_sysdll (Windows only). Owner: B-UI. Never shipped: it stands in for a DLL an
 * attacker drops next to the program or in a searched directory. Its export identifies it once loaded. */
__declspec(dllexport) int bb_sysdll_probe_marker(void) { return 0x5ec0; }
