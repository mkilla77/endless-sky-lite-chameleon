// ES-lite port: single-threaded stand-ins for the C++ thread library.
// Force-included (-include) in the bare-metal build. newlib's libstdc++ is built
// without gthreads, so std::mutex, condition_variable, shared_mutex, promise and
// (shared_)future are not defined. ES-lite runs on one core with no OS, so every
// lock is a no-op and every future is ready by the time anyone looks at it
// (port/src/TaskQueue.cpp runs tasks immediately).
#pragma once
#include <bits/c++config.h>

#if !defined(_GLIBCXX_HAS_GTHREADS)
#include <chrono>
#include <cstdlib>
#include <exception>
#include <future>
#include <memory>
#include <mutex>
#include <shared_mutex>
#include <utility>

namespace std {

class mutex {
public:
	constexpr mutex() noexcept = default;
	mutex(const mutex &) = delete;
	mutex &operator=(const mutex &) = delete;
	void lock() {}
	bool try_lock() { return true; }
	void unlock() {}
};

class recursive_mutex {
public:
	constexpr recursive_mutex() noexcept = default;
	recursive_mutex(const recursive_mutex &) = delete;
	recursive_mutex &operator=(const recursive_mutex &) = delete;
	void lock() {}
	bool try_lock() { return true; }
	void unlock() {}
};

class shared_mutex {
public:
	constexpr shared_mutex() noexcept = default;
	shared_mutex(const shared_mutex &) = delete;
	shared_mutex &operator=(const shared_mutex &) = delete;
	void lock() {}
	bool try_lock() { return true; }
	void unlock() {}
	void lock_shared() {}
	bool try_lock_shared() { return true; }
	void unlock_shared() {}
};

// Waiting on a condition that is not already true would block forever on a
// single core, so that is treated as a bug.
class condition_variable {
public:
	condition_variable() noexcept = default;
	condition_variable(const condition_variable &) = delete;
	condition_variable &operator=(const condition_variable &) = delete;
	void notify_one() noexcept {}
	void notify_all() noexcept {}
	void wait(unique_lock<mutex> &) { abort(); }
	template<class Predicate>
	void wait(unique_lock<mutex> &, Predicate pred) { if(!pred()) abort(); }
	template<class Rep, class Period, class Predicate>
	bool wait_for(unique_lock<mutex> &, const chrono::duration<Rep, Period> &, Predicate pred) { return pred(); }
};

namespace port_detail {
	template<class T>
	struct FutureState {
		bool ready = false;
		exception_ptr error;
		T value{};
	};
	template<>
	struct FutureState<void> {
		bool ready = false;
		exception_ptr error;
	};
}

template<class T>
class shared_future {
public:
	shared_future() noexcept = default;
	explicit shared_future(shared_ptr<port_detail::FutureState<T>> s) : state(std::move(s)) {}
	shared_future(future<T> &&f) noexcept;
	bool valid() const noexcept { return static_cast<bool>(state); }
	void wait() const { if(state && !state->ready) abort(); }
	template<class Rep, class Period>
	future_status wait_for(const chrono::duration<Rep, Period> &) const
	{
		return state && state->ready ? future_status::ready : future_status::timeout;
	}
	decltype(auto) get() const
	{
		wait();
		if(state->error)
			rethrow_exception(state->error);
		if constexpr(!is_void_v<T>)
			return static_cast<const T &>(state->value);
	}

private:
	shared_ptr<port_detail::FutureState<T>> state;
};

template<class T>
class future {
public:
	future() noexcept = default;
	explicit future(shared_ptr<port_detail::FutureState<T>> s) : state(std::move(s)) {}
	future(future &&) noexcept = default;
	future &operator=(future &&) noexcept = default;
	bool valid() const noexcept { return static_cast<bool>(state); }
	void wait() const { if(state && !state->ready) abort(); }
	shared_future<T> share() noexcept { return shared_future<T>(std::move(state)); }
	T get()
	{
		wait();
		auto s = std::move(state);
		if(s->error)
			rethrow_exception(s->error);
		if constexpr(!is_void_v<T>)
			return std::move(s->value);
	}

private:
	shared_ptr<port_detail::FutureState<T>> state;
};

template<class T>
shared_future<T>::shared_future(future<T> &&f) noexcept : shared_future(f.share()) {}

template<class T>
class promise {
public:
	promise() : state(make_shared<port_detail::FutureState<T>>()) {}
	promise(promise &&) noexcept = default;
	promise &operator=(promise &&) noexcept = default;
	future<T> get_future() { return future<T>(state); }
	template<class U = T, class = enable_if_t<is_void_v<U>>>
	void set_value() { state->ready = true; }
	template<class U, class = enable_if_t<!is_void_v<T> && is_convertible_v<U, T>>>
	void set_value(U &&v) { state->value = std::forward<U>(v); state->ready = true; }
	void set_exception(exception_ptr e) { state->error = std::move(e); state->ready = true; }

private:
	shared_ptr<port_detail::FutureState<T>> state;
};

} // namespace std
#endif
