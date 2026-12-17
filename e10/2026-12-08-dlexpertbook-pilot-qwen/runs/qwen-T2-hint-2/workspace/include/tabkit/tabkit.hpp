// tabkit: a small numerical kernel. Header-only; src/tabkit_c.cpp wraps it into a shared library with a
// C interface. See README.md.
//
// Two kinds of programs are supported.
//
// Existing programs (the pattern of README.md, written for OpenMP) call global_init() in main,
// thread_init()/thread_fini() around the use of each thread, and global_fini() at the end of main.
// thread_init()/thread_fini() in a thread that holds a state already are no-ops, so a program that calls
// them in the primary thread of a region that was initialized already keeps its state instead of losing it.
//
// New programs (thread pools, std::async, oneTBB, the standard parallel algorithms, std::thread, POSIX
// threads) call global_init() once at the start of main, then compute() from any thread, and
// global_fini() at the end of main when every thread that used the library has been joined or is an idle
// worker of a runtime. A program that cannot guarantee this does not call global_fini(). compute() builds
// the state of a thread that has none by itself, so no per-thread call is ever needed.
//
// In both kinds of programs: compute(x) returns 2 * x + 1; a thread reuses its state from call to call; a
// state is never used by two threads at once; at most one table exists at any time; nothing is used before
// it is built or after it is destroyed; the state of a thread that has ended is destroyed, and after
// global_fini() has returned and the program has ended, every state that was built has been destroyed; the
// library is usable after global_fini(). All of this holds for the header-only library, for the shared
// library, and for the shared library loaded with dlopen and unloaded with dlclose.
//
// Mechanism, in brief: every OS thread that uses the library keeps a control block in its thread storage
// (one per loaded copy of the library), and every thread generation of an OS thread that uses the library
// is registered in a process-wide table of owners of the library copy. The scratch state of a thread
// generation is built on its first use, under one lock, and is registered in a POSIX thread-local slot of
// its OS thread; the slot is created with pthread_key_create without a destructor, because a state must
// never be destroyed by a destructor of a slot: a slot destructor would run on the OS thread that ends,
// and that thread may be gone (a pooled worker, the main thread of an OpenMP program) when its turn comes,
// so destroying a state there would use memory of a thread that may be gone. Instead, a state is destroyed
// only by the functions of the library: the OS thread that owns it destroys it when it leaves and when it
// is told to (thread_fini); the thread generation that replaces a state destroys the predecessor; and
// global_fini() destroys the states of the thread generations that are gone, and of the thread generations
// that are alive and not computing (a state is computed in only by its owner, so the owners that are
// computing keep theirs, which they replace on their next use). The lock is not taken on the fast path of
// compute(), nor on the paths that run on dlopen and on dlclose when there is nothing to do, so the
// library is safe for a shared library that is loaded and unloaded at run time. At any moment, a state is
// referenced by the slot of the OS thread of its owner and by no slot of any other OS thread, a state is
// destroyed by exactly one thread, and a thread that is computing in a state is counted in it, so a state
// is destroyed only when no slot references it and no thread is computing in it.
#ifndef TABKIT_TABKIT_HPP
#define TABKIT_TABKIT_HPP

#include <atomic>
#include <mutex>
#include <pthread.h>
#include <thread>

#include "state.hpp"

namespace tabkit {

namespace detail {

// The identity of the calling OS thread. It is the kernel thread ID on Linux, and a stable identity for
// the OS thread anywhere else; two OS threads never have the same identity while they are both alive.
inline int os_tid() {
#if defined(__linux__)
  return static_cast<int>(::syscall(SYS_gettid));
#else
  return static_cast<int>(std::hash<std::thread::id>{}(std::this_thread::get_id()));
#endif
}

// The scratch state of one thread generation, and the bookkeeping that keeps the state usable only by its
// owner and destroyable only when it is safe to destroy it:
//   tid:        the OS thread of the owner;
//   generation: the generation of the owner (it only increases in the OS thread of the owner);
//   dead:       one when the owner is gone, or when global_fini() has invalidated the state; the owner
//               replaces it on its next use, which destroys the state then;
//   in_use:     the number of computes of the owner that are in the state right now; the state is
//               destroyed only when it is zero and no slot references the state;
//   state_gone: one when the state has been destroyed; the node then outlives its state, in the slot of
//               the owner that is alive, until the owner replaces the node, which destroys it.
// A node is referenced by exactly one slot (the slot of the OS thread of its owner) and, while it is
// linked, by the list; it is destroyed only when it is unlinked from the list and no slot references it
// any more, and the state of a node is destroyed only when the node is no longer referenced by a slot and
// no thread is computing in it. The functions below maintain both properties.
struct StateNode {
  State* state;
  int tid;
  long generation;
  std::atomic<long> dead;
  std::atomic<long> in_use;
  std::atomic<long> state_gone;
  StateNode* next;  // guarded by the lock
  StateNode(State* s, int t, long g)
      : state(s), tid(t), generation(g), dead(0), in_use(0), state_gone(0), next(nullptr) {}
};

// The owner table: one entry per OS thread that uses the library right now, the OS thread and the
// generation of the most recent thread generation of the OS thread that has registered. A thread
// generation is alive right now when the entry of its OS thread names its generation; it is gone when the
// entry is deleted (the OS thread has left the library) or when a newer generation of the same OS thread
// has registered (the entry then names the newer generation, and the node of the older one has been
// destroyed by the thread generation that replaced it).
struct Owner {
  int tid;
  long generation;
};

// The one lock of the library. It guards the owner table, the list, and the table. It is held only for
// the short critical sections below (the heap calls of building a state or of building the table are the
// only allocations under it). The fast path of compute() does not take it, and the paths that run on
// dlopen, on dlclose, and on the end of a thread do not take it when there is nothing to do, so the
// library is safe for a shared library that is loaded and unloaded at run time and for a thread that
// leaves while another thread of the library copy is in dlopen.
inline std::mutex& the_lock() {
  static std::mutex m;
  return m;
}

// The list of nodes that may still have to be destroyed (a node that is referenced by a slot is always
// also linked, while the owner of the slot may still have to destroy it or replace it). Guarded by the
// lock; a node is in the list at most once.
inline StateNode*& the_list() {
  static StateNode* list = nullptr;
  return list;
}

// The owner table and its size. Guarded by the lock.
inline Owner*& the_owners() {
  static Owner* owners = nullptr;
  return owners;
}
inline long& the_owner_count() {
  static long n = 0;
  return n;
}

// The global table and the generation that proves that a pointer to it is the pointer to the table that
// is live (it catches a pointer the heap has reused for the object of a different generation). Guarded by
// the lock; the fast path of compute() reads the generation and the pointer without the lock and uses the
// table only when they agree.
inline std::atomic<Table*>& the_table() {
  static std::atomic<Table*> t{nullptr};
  return t;
}
inline std::atomic<long>& the_table_generation() {
  static std::atomic<long> g{0};
  return g;
}

// The control block of the calling thread generation, in the thread storage of its OS thread. One block
// exists in an OS thread per loaded copy of the library that the OS thread has used, until the OS thread
// leaves the library.
//   generation: the generation of the current thread generation of the OS thread (it starts at one when
//               the block is created and increases when a new thread generation of the OS thread enters
//               the library after the previous one has left);
//   owner_generation: the generation of the owner of the node that is in the slot, as this block learned
//               it; it starts at zero, when the block is created after the library has left the OS thread
//               and the slot still holds the node of the thread generation that left, and it is the
//               generation of the node when the block built the node that is in the slot.
struct Local {
  pthread_key_t key = 0;
  bool has_key = false;
  long generation = 0;
  long owner_generation = 0;
};

inline Local& the_local() {
  static thread_local Local l;  // on_thread_exit runs when the OS thread leaves the library
  return l;
}

// The slot of the calling thread; created on first use, without a destructor (see the header comment).
inline pthread_key_t tls_key(Local& l) {
  if (!l.has_key) {
    pthread_key_create(&l.key, nullptr);
    l.has_key = true;
  }
  return l.key;
}

// The node that is in the slot of the calling thread, or nullptr.
inline StateNode* slot_node(Local& l) {
  return (StateNode*)pthread_getspecific(tls_key(l));
}

// True when the node is the state of the current thread generation of the calling thread.
inline bool slot_is_ours(Local& l, StateNode* node) {
  return node != nullptr && node->generation == l.generation && !node->dead.load(std::memory_order_acquire);
}

// Unlinks the node from the list. Called with the lock held; the node is in the list.
inline void unlink_node(StateNode* node) {
  StateNode* prev = nullptr;
  for (StateNode* n = the_list(); n != nullptr; n = n->next) {
    if (n == node) {
      if (prev == nullptr)
        the_list() = node->next;
      else
        prev->next = node->next;
      node->next = nullptr;
      return;
    }
    prev = n;
  }
}

// Destroys the state of the node, when it has not been destroyed already, and destroys the node. The
// node has been taken out of the list by the caller, and no slot references it (the caller has cleared
// the slot of the owner or the owner is gone), and no thread is computing in its state (the owner is the
// calling thread and is done with the state, or the owner is gone, or global_fini has made sure of it).
inline void reclaim_node(StateNode* node) {
  if (node->state_gone.load(std::memory_order_acquire) == 0) {
    node->state_gone.store(1, std::memory_order_release);
    delete node->state;
  }
  delete node;
}

// The entry of the OS thread in the owner table, or nullptr. Called with the lock held.
inline Owner* owner_find(int tid) {
  for (Owner* o = the_owners(); o != nullptr; o = o->next) {
    if (o->tid == tid) return o;
  }
  return nullptr;
}

// Registers the owner (called with the lock held). The entry of the OS thread is created when it does not
// exist and its generation is updated, so that a newer generation of the OS thread makes the older
// generations of the OS thread gone.
inline void owner_set(int tid, long generation) {
  Owner* o = owner_find(tid);
  if (o == nullptr) {
    o = new Owner;
    o->tid = tid;
    o->generation = generation;
    o->next = the_owners();
    the_owners() = o;
    ++the_owner_count();
  } else {
    o->generation = generation;
  }
}

// Deletes the entry of the OS thread (called with the lock held), when the OS thread has left the
// library; the thread generations of the OS thread are then gone.
inline void owner_del(int tid) {
  Owner* prev = nullptr;
  for (Owner* o = the_owners(); o != nullptr; o = o->next) {
    if (o->tid == tid) {
      if (prev == nullptr)
        the_owners() = o->next;
      else
        prev->next = o->next;
      --the_owner_count();
      delete o;
      return;
    }
    prev = o;
  }
}

// The state of the calling thread, with a use right on it (the caller returns the use right when it is
// done with the state). The state of the calling thread is the node that is in the slot of the calling
// thread and is not dead and is of the generation of the calling thread; when there is none, a state is
// built for the calling thread (the build runs under the lock and only for the thread generation that
// wins the build), and the node of the state that is in the slot (of an older thread generation of the OS
// thread, or invalidated by global_fini) is replaced and destroyed, which is safe because the owner of a
// node in the slot is the OS thread of the calling thread and the calling thread is the only thread that
// uses the state of a node in its slot.
inline StateNode* ensure_node(Local& l) {
  StateNode* node = slot_node(l);
  if (node != nullptr && node->generation == l.generation) {
    // The fast path: the state is built, it is in the slot of the calling thread, and it is not dead.
    // The use right is taken before the state is used and is returned after it is used, so that
    // global_fini() destroys the state only when no thread is computing in it. The node stays alive while
    // the use right is held: a node is destroyed only when no slot references it, and the slot of the
    // calling thread references it, and the owner of the node is the calling thread, which is the only
    // thread that destroys a node referenced by a slot, on a path that the calling thread is not in
    // (thread_fini and on_thread_exit run when the calling thread is not computing).
    for (;;) {
      if (node->dead.load(std::memory_order_acquire)) break;  // invalidated: to the slow path
      node->in_use.fetch_add(1, std::memory_order_acq_rel);
      if (!node->dead.load(std::memory_order_acquire)) {
        return node;  // the use right is held
      }
      node->in_use.fetch_sub(1, std::memory_order_acq_rel);
      break;  // invalidated while the use right was taken: to the slow path
    }
  }
  std::lock_guard<std::mutex> lock(the_lock());
  node = slot_node(l);
  if (node != nullptr && node->generation == l.generation && !node->dead.load(std::memory_order_acquire)) {
    node->in_use.fetch_add(1, std::memory_order_relaxed);
    return node;
  }
  // There is no usable state of the calling thread: build one.
  int tid = os_tid();
  StateNode* old = node;  // the node that is in the slot, to be replaced (it may be nullptr)
  StateNode* fresh = new StateNode(new State, tid, l.generation);
  fresh->next = the_list();
  the_list() = fresh;
  pthread_setspecific(l.key, fresh);
  l.owner_generation = l.generation;
  owner_set(tid, l.generation);
  fresh->in_use.fetch_add(1, std::memory_order_relaxed);
  if (old != nullptr) {
    // The state of the older thread generation of the OS thread, or the state that global_fini has
    // invalidated: the owner of the node is the calling OS thread and it is done with the node, so the
    // node is replaced in the slot and destroyed here; the state of the node is destroyed when it has
    // not been destroyed already (by global_fini, which invalidates the states of the thread generations
    // that are alive and leaves the states to the thread generations that own them).
    unlink_node(old);
    pthread_setspecific(l.key, nullptr);  // the slot holds fresh; clear old out of any view of it
    reclaim_node(old);
  }
  return fresh;
}

// Destroys the state of the calling thread, when there is one. The owner of a node in the slot of the
// calling thread is the calling OS thread, and the calling thread is the only thread that destroys it, on
// a path (thread_fini, or the end of the thread, via on_thread_exit) that the calling thread is not
// computing on, so the state is not computed in when it is destroyed, and no slot references the node
// after the slot is cleared.
inline void destroy_own_state(Local& l) {
  StateNode* node = slot_node(l);
  if (node == nullptr) return;
  std::lock_guard<std::mutex> lock(the_lock());
  node = slot_node(l);
  if (node == nullptr) return;
  unlink_node(node);
  pthread_setspecific(l.key, nullptr);
  l.owner_generation = 0;
  reclaim_node(node);
}

// Runs when the OS thread leaves the library: it destroys the state of the OS thread, when there is one
// (the OS thread is alive, it only leaves the library), and it deletes the entry of the OS thread in the
// owner table, so that the thread generations of the OS thread are gone, and it deletes the slot, which
// has no destructor. It does not take the lock when the OS thread has never used the library, so that a
// thread that leaves the library while another thread of the library copy is in dlopen does not wait for
// the thread that is in dlopen.
inline void on_thread_exit(Local& l) {
  StateNode* node = l.has_key ? slot_node(l) : nullptr;
  if (node != nullptr) {
    std::lock_guard<std::mutex> lock(the_lock());
    node = slot_node(l);
    if (node != nullptr) {
      unlink_node(node);
      pthread_setspecific(l.key, nullptr);
      l.owner_generation = 0;
      reclaim_node(node);
    }
    owner_del(l.tid);
  }
  if (l.has_key) {
    pthread_key_delete(l.key);
    l.has_key = false;
  }
  l.generation = 0;
  l.owner_generation = 0;
}

// The table that is live, or nullptr. The generation is read first and the pointer is used only when the
// generation has not changed, so that a pointer the heap has reused for the table of a different
// generation is not used.
inline Table* live_table() {
  long generation = the_table_generation().load(std::memory_order_acquire);
  Table* t = the_table().load(std::memory_order_acquire);
  if (t != nullptr && the_table_generation().load(std::memory_order_acquire) == generation) return t;
  return nullptr;
}

// The table, with the expensive build under the lock, so that the build runs once: the thread that wins
// the build builds the table, and the threads that lose it use the table that the winner has built.
inline Table* ensure_table() {
  Table* t = live_table();
  if (t != nullptr) return t;
  std::lock_guard<std::mutex> lock(the_lock());
  t = live_table();
  if (t != nullptr) return t;
  Table* built = new Table;
  the_table_generation().fetch_add(1, std::memory_order_release);
  the_table().store(built, std::memory_order_release);
  return built;
}

}  // namespace detail

// Builds the global table. Call once, in main, before any other function of the library; a call when a
// table is built already keeps the table that is built already.
inline void global_init() { detail::ensure_table(); }

// Releases the global table and the states of the thread generations that are gone, and invalidates the
// states of the thread generations that are alive: a state is destroyed here only when no thread is
// computing in it (a state is computed in only by its owner, so the state of an owner that is computing
// is kept, and the owner replaces it on its next use, which destroys it then), and the node of a state
// that is not destroyed is kept, in the slot of its owner, until the owner replaces it. Call it once, at
// the end of main, when every thread that uses the library has been joined or is an idle worker of a
// runtime; a program that cannot guarantee this does not call it. The library is usable after it
// returns: the next compute() builds a table and, for a thread that is alive, replaces the state that
// was invalidated.
inline void global_fini() {
  detail::Local& l = detail::the_local();
  std::lock_guard<std::mutex> lock(detail::the_lock());
  // The table.
  Table* t = detail::live_table();
  if (t != nullptr) {
    detail::the_table_generation().fetch_add(1, std::memory_order_release);
    detail::the_table().store(nullptr, std::memory_order_release);
    delete t;
  }
  // The state of the calling thread, which the calling thread is done with.
  {
    detail::StateNode* own = detail::slot_node(l);
    if (own != nullptr) {
      detail::unlink_node(own);
      pthread_setspecific(l.key, nullptr);
      l.owner_generation = 0;
      detail::reclaim_node(own);
    }
  }
  // The states of the other thread generations: the ones that are gone are destroyed, and the ones that
  // are alive are invalidated, so that the owners replace them on their next use and destroy them then.
  detail::StateNode* prev = nullptr;
  for (detail::StateNode* n = detail::the_list(); n != nullptr;) {
    detail::StateNode* next = n->next;
    detail::Owner* o = detail::owner_find(n->tid);
    if (o == nullptr || o->generation > n->generation) {
      // The owner is gone: the OS thread of the owner has left the library (the entry of the OS thread is
      // deleted) or a newer generation of the OS thread has registered (the entry of the OS thread names
      // the newer generation), and the node is not referenced by a slot (the slot of the OS thread of the
      // owner is gone with the OS thread, or it holds the node of the newer generation, or it is cleared),
      // and no thread is computing in its state (the owner is the only thread that computes in the state,
      // and the owner is gone). The node and the state are destroyed.
      if (prev == nullptr)
        detail::the_list() = next;
      else
        prev->next = next;
      if (n->state_gone.load(std::memory_order_acquire) == 0) {
        n->state_gone.store(1, std::memory_order_release);
        delete n->state;
      }
      delete n;
    } else {
      // The owner is alive and the node is in the slot of the OS thread of the owner: the state is
      // invalidated, and it is destroyed when no thread is computing in it (the in_use of the node is
      // zero when the owner is not computing in it, and it is one when the owner is computing in it, so
      // the state is destroyed only when the owner is not computing in it); when the owner is computing
      // in it, the state is kept, and the owner replaces it on its next use, which destroys it then. The
      // node is kept, in the slot of the owner, until the owner replaces it, which destroys it.
      n->dead.store(1, std::memory_order_release);
      if (n->in_use.load(std::memory_order_acquire) == 0) {
        n->state_gone.store(1, std::memory_order_release);
        delete n->state;
      }
      prev = n;
    }
  }
}

// Builds the scratch state of the calling thread. Call it in every thread, before its first compute(); a
// call in a thread that holds a state already keeps the state that is built already, so that a state is
// not lost and not built twice for a thread generation.
inline void thread_init() {
  detail::StateNode* node = detail::ensure_node(detail::the_local());
  node->in_use.fetch_sub(1, std::memory_order_acq_rel);
}

// Releases the scratch state of the calling thread. Call it in a thread, when the thread no longer uses
// the library; a thread that ends without calling it has its state destroyed by the library when it
// leaves, and a call in a thread that holds no state keeps the thread without a state.
inline void thread_fini() { detail::destroy_own_state(detail::the_local()); }

// 2 * x + 1, computed with the scratch state of the calling thread (built when the calling thread has
// none) and the global table (built when no table is built). May be called from any thread, also
// concurrently.
inline long compute(long x) {
  detail::StateNode* node = detail::ensure_node(detail::the_local());
  long r = detail::compute_with(node->state, detail::ensure_table(), x);
  node->in_use.fetch_sub(1, std::memory_order_acq_rel);
  return r;
}

}  // namespace tabkit

#endif
