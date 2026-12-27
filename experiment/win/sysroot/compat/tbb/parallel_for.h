#pragma once
#include "blocked_range.h"
/* PROTOTYPE: serial. A production build needs a small thread pool or oneTBB built from source. */
namespace tbb { struct simple_partitioner {}; struct auto_partitioner {}; template <class R, class F> void parallel_for(R const& r, F const& f) { if (!r.empty()) f(r); } template <class R, class F, class P> void parallel_for(R const& r, F const& f, P const&) { parallel_for(r, f); } template <class I, class F> void parallel_for(I b, I e, F const& f) { for (; b < e; ++b) f(b); } }
