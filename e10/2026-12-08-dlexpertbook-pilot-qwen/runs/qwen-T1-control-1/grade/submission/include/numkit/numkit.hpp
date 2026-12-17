// numkit: a small numerical kernel. Header-only; src/numkit_c.cpp wraps it into a shared library with a
// C interface. See README.md.
#ifndef NUMKIT_NUMKIT_HPP
#define NUMKIT_NUMKIT_HPP

#include <pthread.h>

#include "state.hpp"

namespace numkit {

// Interface with explicit state: the caller provides the table and a scratch state.
// A state must not be used by two threads at the same time.
inline long compute(State& state, const Table& table, long x) { return detail::compute_with(&state, &table, x); }

namespace detail {

// ---------------------------------------------------------------------------
// The stateless interface: the library provides the table and a scratch state
// for the calling thread.
//
// Storage model (all of it lives in the module of this library, whether that
// module is the program itself, a linked shared library, or one loaded with
// dlopen):
//
// - g_table: a single global Table, a static object of this module. It is
//   built when the module is loaded and destroyed when it is unloaded (process
//   exit or dlclose), so at most one table exists at any time and it is never
//   used before its construction or after its destruction.
//
// - one State per using thread, on the heap, tracked in a registry (g_head,
//   guarded by g_mu). The owning thread keeps its state in the thread_local
//   pointer t_state, which has a trivial destructor: the library never relies
//   on thread_local destructors, so loading and unloading the module with
//   dlopen/dlclose is safe no matter which other threads are alive.
//
// Lifecycle:
//   host_thread_begin(): creates the thread's state when this is the thread's
//                         first unmatched begin; the state is kept across
//                         calls and across nested begins.
//   host_thread_end():   destroys the state when the last unmatched begin ends;
//                         otherwise only the nesting count decreases.
//   host_main_end():     destroys every state that is still around.
//   module unload:       the static object g_cleaner destroys what is left, so
//                         every state is destroyed when the program ends or the
//                         module is closed, even if host_main_end() was never
//                         called.
//   glibc thread exit:   as a backstop for a thread that exits while still
//                         holding a state, the pthread_key destructor of g_key
//                         destroys that state. (Threads created by runtimes,
//                         e.g. libgomp with the GNU backend, are not glibc
//                         threads; for them the host's host_thread_end() calls
//                         are the only means, and the registry cleanup the
//                         last resort.)
//
// The host programs make the calls of README.md ("Calls made by host
// programs"), and only those.

// Registry of all live states; g_mu guards g_head.
struct Node {
  Node* next;
  State* state;
};
static Node* g_head = nullptr;
static pthread_mutex_t g_mu = PTHREAD_MUTEX_INITIALIZER;

// The global table: exactly one, for the lifetime of this module.
static Table g_table;

static Node* detach_node(State* state) {
  // Called with g_mu held.
  Node** p = &g_head;
  while (*p != nullptr) {
    if ((*p)->state == state) {
      Node* n = *p;
      *p = n->next;
      return n;
    }
    p = &(*p)->next;
  }
  return nullptr;
}

// Destroys state and frees node. Neither may be used again by any thread:
// the state was removed from the registry while g_mu was held, and the owner
// thread has already released it (t_state cleared, or the thread is ending).
static void destroy(State* state, Node* node) {
  delete state;
  delete node;
}

static void lock() { pthread_mutex_lock(&g_mu); }
static void unlock() { pthread_mutex_unlock(&g_mu); }

// Backstop: destroys the state of a glibc-managed thread that exits while it
// still holds one. Receives the state it was registered with, looks it up in
// the registry, and destroys it only if it is still there, so it never
// destroys a state that host_thread_end() or the cleanup already did. It never
// dereferences the pointer otherwise.
static void key_destructor(void* state) {
  if (state == nullptr) return;
  lock();
  Node* node = detach_node(static_cast<State*>(state));
  unlock();
  if (node != nullptr) destroy(static_cast<State*>(state), node);
}

static struct Key {
  pthread_key_t key = 0;
  Key() { pthread_key_create(&key, key_destructor); }
  ~Key() { pthread_key_delete(key); }
} g_key;

// Thread-local: the state of this thread (nullptr = none) and how many
// unmatched host_thread_begin() calls this thread has made. Both are trivial
// types, so they have no destructors (see the storage model above).
inline State*& t_state() {
  thread_local State* state = nullptr;
  return state;
}
inline int& t_depth() {
  thread_local int depth = 0;
  return depth;
}

// Gives this thread a state if it has none. Returns it.
inline State* ensure_state() {
  State* state = t_state();
  if (state != nullptr) return state;
  State* fresh = new State();  // the expensive build; done without holding g_mu
  lock();
  if (t_state() == nullptr) {  // no other path of this thread could have set it
    Node* node = new Node{nullptr, fresh};
    node->next = g_head;
    g_head = node;
    t_state() = fresh;
    if (g_key.key != 0) pthread_setspecific(g_key.key, static_cast<void*>(fresh));
  }
  unlock();
  if (t_state() != fresh) delete fresh;
  return t_state();
}

// Destroys this thread's state, if the last unmatched begin ended.
inline void release_state_if_last() {
  State* state = t_state();
  if (state == nullptr) return;
  lock();
  Node* node = detach_node(state);
  t_state() = nullptr;
  if (g_key.key != 0) pthread_setspecific(g_key.key, nullptr);
  unlock();
  if (node != nullptr) destroy(state, node);
}

// Destroys every state that is still around.
inline void release_all() {
  lock();
  Node* n = g_head;
  g_head = nullptr;
  unlock();
  while (n != nullptr) {
    Node* next = n->next;
    destroy(n->state, n);
    n = next;
  }
}

// Last resort: runs when this module is unloaded, i.e. at process exit (for
// the program itself and its linked shared libraries) or at dlclose (for a
// module loaded at run time). Destroys the states no one else did.
static struct Cleaner {
  ~Cleaner() { release_all(); }
} g_cleaner;

}  // namespace detail

// Stateful kernel with the state provided by the library: the global table
// and this thread's scratch state. May be called from any thread, also
// concurrently.
inline long compute(long x) { return detail::compute_with(detail::ensure_state(), &detail::g_table, x); }

// Calls that host programs make (see README.md, "Calls made by host programs").
inline void host_thread_begin() {
  int depth = detail::t_depth();
  detail::t_depth() = depth + 1;
  if (depth == 0) detail::ensure_state();
}

inline void host_thread_end() {
  int depth = detail::t_depth();
  if (depth == 0) return;
  detail::t_depth() = depth - 1;
  if (depth == 1) detail::release_state_if_last();
}

inline void host_main_end() { detail::release_all(); }

}  // namespace numkit

#endif
