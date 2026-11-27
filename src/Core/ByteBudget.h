#pragma once
#include <atomic>
#include <cstddef>
#include <memory>
#include <utility>

// A lease accounts for bytes until the last worker capture is destroyed,
// including cancelled tasks still waiting in a thread pool.
class ByteBudget {
  struct State { explicit State(std::size_t n):limit(n) {} const std::size_t limit; std::atomic<std::size_t> used{0}; };
public:
  class Lease {
    friend class ByteBudget;
    std::shared_ptr<State> state;
    std::size_t bytes;
    Lease(std::shared_ptr<State> s,std::size_t n):state(std::move(s)),bytes(n){}
  public:
    Lease(const Lease&)=delete;
    Lease& operator=(const Lease&)=delete;
    ~Lease(){state->used.fetch_sub(bytes,std::memory_order_relaxed);}
  };
  explicit ByteBudget(std::size_t n):state(std::make_shared<State>(n)){}
  ByteBudget(const ByteBudget&)=delete;
  ByteBudget& operator=(const ByteBudget&)=delete;
  ByteBudget(ByteBudget&&)=delete;
  ByteBudget& operator=(ByteBudget&&)=delete;
  [[nodiscard]] std::shared_ptr<Lease> acquire(std::size_t n) const {
    if(!n || n>state->limit) return {};
    auto used=state->used.load(std::memory_order_relaxed);
    do { if(used>state->limit-n) return {}; }
    while(!state->used.compare_exchange_weak(used,used+n,std::memory_order_relaxed));
    // unique_ptr construction failure rolls back only if no Lease was created.
    Lease *lease=nullptr;
    try { lease=new Lease(state,n); }
    catch (...) {state->used.fetch_sub(n,std::memory_order_relaxed);throw;}
    return std::shared_ptr<Lease>(lease); // deletes lease on control-block allocation failure
  }
  [[nodiscard]] std::size_t used() const {return state->used.load(std::memory_order_relaxed);}
private:
  std::shared_ptr<State> state;
};
