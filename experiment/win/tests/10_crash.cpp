// Every way to die: the handler must run, and the exit code must name the cause.
#include <csignal>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <exception>
#include <signal.h>
#include <stdexcept>
#include <string>
#include <thread>
struct D { std::string s = "x"; ~D() { std::fprintf(stderr, "destructor ran\n"); } };
[[gnu::noinline]] static int overflow(int n) { volatile char p[6000]; p[n % 6000] = char(n); return overflow(n + 1) + p[(n * 7) % 6000]; }
[[gnu::noinline]] static void boom() { D d; throw std::runtime_error("boom"); }
static void quiet() noexcept { boom(); }
static void on(int s, siginfo_t* i, void*) { char big[9000]; std::snprintf(big, sizeof big, "handler signal=%d addr=%p\n", s, i->si_addr); std::fputs(big, stderr); std::fflush(stderr); }
int main(int, char** argv) { struct sigaction a = {}; a.sa_sigaction = on; a.sa_flags = SA_SIGINFO | SA_RESETHAND; for (int s : {SIGSEGV, SIGILL, SIGFPE, SIGABRT}) sigaction(s, &a, nullptr); std::string m = argv[1];
  if (m == "av") *(volatile int*)16 = 1; if (m == "stack") return overflow(1); if (m == "stackthread") std::thread([] { overflow(1); }).join(); if (m == "throw") boom(); if (m == "throwthread") std::thread(boom).join(); if (m == "noexcept") quiet();
  if (m == "rethrow") { try { boom(); } catch (std::exception&) { throw; } } if (m == "abort") std::abort(); if (m == "handler") { std::set_terminate([] { std::fprintf(stderr, "set_terminate ran\n"); std::_Exit(7); }); boom(); } return 0; }
