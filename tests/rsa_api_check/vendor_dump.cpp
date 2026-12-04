// rsa_api_dump() from the vendor's RSA_API.h, the only file that includes it
#include "RSA_API.h"

#include "rsa_api_dump.hpp" // after the declarations it expands

std::vector<std::string> vendor_dump() { return rsa_api_dump(); }
