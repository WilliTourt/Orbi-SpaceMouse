#include "controller.h"
#include <cstdlib>

extern "C" void * __RPC_USER midl_user_allocate(size_t size) { return std::malloc(size); }
extern "C" void __RPC_USER midl_user_free(void *p) { std::free(p); }
