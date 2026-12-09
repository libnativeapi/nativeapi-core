#include <cstddef>
#include <cstdlib>

// Single-threaded WASI sysroots (including Swift's WASI.sdk) ship libc++abi
// without C++ exception unwinding or __cxa_thread_atexit. Provide weak stubs
// so standard C++ code and libc++ headers link without -fno-exceptions or
// cross-platform preprocessor guards, while yielding cleanly to a fuller
// runtime if one is linked.
namespace {

struct ThreadAtExitNode {
  void (*dtor)(void*);
  void* obj;
  ThreadAtExitNode* next;
};

ThreadAtExitNode* g_thread_atexit_head = nullptr;
bool g_atexit_registered = false;

void RunThreadAtExitHandlers() {
  while (g_thread_atexit_head) {
    ThreadAtExitNode* node = g_thread_atexit_head;
    g_thread_atexit_head = node->next;
    if (node->dtor) node->dtor(node->obj);
    std::free(node);
  }
}

}  // namespace

extern "C" {

__attribute__((weak)) void* __cxa_allocate_exception(size_t) {
  std::abort();
}

__attribute__((weak)) void __cxa_throw(void*, void*, void (*)(void*)) {
  std::abort();
}

__attribute__((weak)) void* __cxa_begin_catch(void*) {
  std::abort();
}

__attribute__((weak)) void __cxa_end_catch() {
  std::abort();
}

__attribute__((weak)) void __cxa_rethrow() {
  std::abort();
}

__attribute__((weak)) int __cxa_thread_atexit(void (*dtor)(void*), void* obj, void*) {
  if (!g_atexit_registered) {
    g_atexit_registered = true;
    std::atexit(RunThreadAtExitHandlers);
  }
  auto* node = static_cast<ThreadAtExitNode*>(std::malloc(sizeof(ThreadAtExitNode)));
  if (!node) return -1;
  node->dtor = dtor;
  node->obj = obj;
  node->next = g_thread_atexit_head;
  g_thread_atexit_head = node;
  return 0;
}

}  // extern "C"
