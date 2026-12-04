// rsa_api_declarations.hpp against the vendor's RSA_API.h. The two cannot share a translation unit, so vendor_dump.cpp expands the vendor side.
#include <cstddef>
#include <string>
#include <vector>

#include <gtest/gtest.h>

#include "soapy_rsa_private/rsa_api_declarations.hpp"

#include "rsa_api_dump.hpp" // after the declarations it expands

std::vector<std::string> vendor_dump();

TEST(RsaApiDeclarations, MatchTheVendorHeader) {
  auto const ours = rsa_api_dump();
  auto const vendor = vendor_dump();
  ASSERT_EQ(ours.size(), vendor.size());
  for(size_t i = 0; i < ours.size(); ++i) {
    EXPECT_EQ(ours[i], vendor[i]);
  }
}
