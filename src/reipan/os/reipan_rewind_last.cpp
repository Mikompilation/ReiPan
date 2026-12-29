/* Linked after every file of the game (CMakeLists.txt, reipan_rewind.h). */

extern "C" {
alignas(64) char reipan_rewind_data_last[64] = {1};
alignas(64) char reipan_rewind_bss_last[64];
}
