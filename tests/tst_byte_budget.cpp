#include "../src/Core/ByteBudget.h"
#include <cassert>
#include <thread>
#include <vector>
#include <iostream>
#include <limits>
#include <type_traits>
static_assert(!std::is_copy_constructible_v<ByteBudget> && !std::is_move_constructible_v<ByteBudget>);
static_assert(!std::is_copy_assignable_v<ByteBudget> && !std::is_move_assignable_v<ByteBudget>);
int main(){
  ByteBudget budget(1024);
  assert(!budget.acquire(0));assert(!budget.acquire(std::numeric_limits<std::size_t>::max()));
  auto a=budget.acquire(900);assert(a&&budget.used()==900);
  auto copy=a;a.reset();assert(budget.used()==900);assert(!budget.acquire(125));
  auto b=budget.acquire(124);assert(b&&budget.used()==1024);b.reset();copy.reset();assert(budget.used()==0);
  std::vector<std::thread> threads;
  for(int i=0;i<8;i++)threads.emplace_back([&](){for(int j=0;j<10000;j++){auto lease=budget.acquire(100);assert(lease);assert(budget.used()<=1024);}});
  for(auto &t:threads)t.join();assert(budget.used()==0);
  std::shared_ptr<ByteBudget::Lease> surviving;
  {ByteBudget shortLived(9);surviving=shortLived.acquire(9);assert(surviving);}
  surviving.reset();
  std::cout<<"PASS shared lease accounting, cancellation lifetime, overflow, concurrent reservations (80000)\n";
}
