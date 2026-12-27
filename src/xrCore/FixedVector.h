#ifndef FixedVectorH
#define FixedVectorH
#pragma once

#include <atomic>

// Logs that a list with a fixed capacity was full. The signature names its type.
XRCORE_API void fixed_list_overflow(const char* signature);

// A list with a fixed capacity. Elements that do not fit are dropped, and the
// first loss of each list type is logged. Nothing is written past the end.
template <class T, const int dim>
class svector
{
public:
	typedef size_t size_type;
	typedef T value_type;
	typedef value_type* iterator;
	typedef const value_type* const_iterator;
	typedef value_type& reference;
	typedef const value_type& const_reference;

private:
	value_type array[dim];
	u32 count;

#if defined(_MSC_VER)
	__declspec(noinline)
#else
	__attribute__((noinline, cold))
#endif
	static void report_overflow()
	{
		static std::atomic<bool> reported{false};
		if (!reported.exchange(true, std::memory_order_relaxed))
#if defined(_MSC_VER)
			fixed_list_overflow(__FUNCSIG__);
#else
			fixed_list_overflow(__PRETTY_FUNCTION__);
#endif
	}

public:
	svector() : count(0)
	{
	}

	svector(iterator p, int c)
	{
		assign(p, c);
	}

	IC iterator begin() { return array; }
	IC iterator end() { return array + count; }
	IC const_iterator begin() const { return array; }
	IC const_iterator end() const { return array + count; }
	IC u32 size() const { return count; }
	IC void clear() { count = 0; }
	// For callers that must not lose the element: tells whether one more fits.
	IC bool has_room() const
	{
		if (count < u32(dim)) return true;
		report_overflow();
		return false;
	}

	IC void resize(int c)
	{
		VERIFY(c <= dim);
		if (c > dim)
		{
			report_overflow();
			c = dim;
		}
		count = c;
	}

	IC void reserve(int c)
	{
	}

	IC void push_back(value_type e)
	{
		VERIFY(count < dim);
		if (has_room()) array[count++] = e;
	}

	IC void pop_back()
	{
		VERIFY(count);
		count--;
	}

	IC reference operator[](u32 id)
	{
		VERIFY(id < count);
		return array[id];
	}

	IC const_reference operator[](u32 id) const
	{
		VERIFY(id < count);
		return array[id];
	}

	IC reference front() { return array[0]; }
	IC reference back() { return array[count - 1]; }
	// The element that inc() adds. In a full list it is the last one, and inc()
	// leaves the size as it is.
	IC reference last()
	{
		VERIFY(count < dim);
		return array[has_room() ? count : dim - 1];
	}

	IC const_reference front() const { return array[0]; }
	IC const_reference back() const { return array[count - 1]; }
	IC const_reference last() const
	{
		VERIFY(count < dim);
		return array[has_room() ? count : dim - 1];
	}

	IC void inc() { if (has_room()) count++; }
	IC bool empty() const { return 0 == count; }

	IC void erase(u32 id)
	{
		VERIFY(id < count);
		count--;
		for (u32 i = id; i < count; i++)
			array[i] = array[i + 1];
	}

	IC void erase(iterator it) { erase(u32(it - begin())); }

	IC void insert(u32 id, reference V)
	{
		VERIFY(id < count);
		if (!has_room()) return;
		for (int i = count; i > int(id); i--) array[i] = array[i - 1];
		count++;
		array[id] = V;
	}

	IC void assign(iterator p, int c)
	{
		VERIFY(c > 0 && c < dim);
		resize(c);
		CopyMemory(array, p, count*sizeof(value_type));
	}

	IC BOOL equal(const svector<value_type, dim>& base) const
	{
		if (size() != base.size()) return FALSE;
		for (u32 cmp = 0; cmp < size(); cmp++) if ((*this)[cmp] != base[cmp]) return FALSE;
		return TRUE;
	}
};

#endif
