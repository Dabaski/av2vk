// Proves the generated spec table header compiles and carries expected values.
// Source: spec/av2_v1.0.0/attachments/*.h via tools/codegen/av2_spec_tables.py.
#include <cstdio>
#include <cstring>

#include "av2_spec_tables.h"

namespace st = av2vk::generated::spec_tables;

int main() {
  if (std::strcmp(st::kAdjusted_Tx_Size[0], "TX_4X4") != 0) {
    std::printf("FAIL: kAdjusted_Tx_Size[0] != TX_4X4\n");
    return 1;
  }
  if (st::kAdst_Kernel16[0] != 8 || st::kAdst_Kernel16[255] != -8) {
    std::printf("FAIL: kAdst_Kernel16 boundary values\n");
    return 1;
  }
  if (st::kMode_To_Angle[0] != 0 || st::kMode_To_Angle[1] != 90 ||
      st::kMode_To_Angle[2] != 180 || st::kMode_To_Angle[7] != 203) {
    std::printf("FAIL: kMode_To_Angle values\n");
    return 1;
  }
  if (st::kWarped_Filters[0] != 127 || st::kWarped_Filters[1] != 1) {
    std::printf("FAIL: kWarped_Filters values\n");
    return 1;
  }
  std::printf("spec_tables_test PASS (generated Section 9 tables compile and match)\n");
  return 0;
}
