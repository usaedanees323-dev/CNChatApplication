#include "sha256.h"
#include <iostream>
int main() {
    bool ok = sha256_hex(sha256("abc", 3)) == "ba7816bf8f01cfea414140de5dae2223b00361a396177a9cb410ff61f20015ad";
    std::string big(1000000, 'a');
    ok = ok && sha256_hex(sha256(big.data(), big.size())) == "cdc76e5c9914fb9281a1c7e284d73e67f1809a48a497200e046d39ccc7112cd0";
    std::cout << (ok ? "SHA256_OK" : "SHA256_FAIL") << std::endl; return ok ? 0 : 1;
}
