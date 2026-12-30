/* TaskQueue.cpp (ES-lite port)
Replaces Endless Sky's worker-thread TaskQueue with a synchronous one: Run()
executes the async part at once, on the caller's thread, and queues the sync
part for ProcessSyncTasks(), so the order of effects matches the threaded
version with a single worker. Based on source/TaskQueue.cpp of Endless Sky
v0.11.4 (GPL-3.0-or-later); this file is under the same licence.
*/

#include "TaskQueue.h"

#include <exception>

using namespace std;



void TaskQueue::SetWorkerThreadCount(uint64_t)
{
}



TaskQueue::~TaskQueue()
{
	Wait();
}



shared_future<void> TaskQueue::Run(function<void()> asyncTask, function<void()> syncTask)
{
	promise<void> done;
	shared_future<void> result = done.get_future().share();
	try {
		if(asyncTask)
			asyncTask();
	}
	catch(...)
	{
		// As in the threaded version: rethrow the exception on the main thread.
		auto exception = current_exception();
		syncTask = [exception] { rethrow_exception(exception); };
	}
	if(syncTask)
		syncTasks.push(std::move(syncTask));
	done.set_value();
	return result;
}



void TaskQueue::ProcessSyncTasks()
{
	for(int i = 0; !syncTasks.empty() && i < MAX_SYNC_TASKS; ++i)
	{
		auto task = std::move(syncTasks.front());
		syncTasks.pop();
		task();
	}
}



void TaskQueue::Wait()
{
}



bool TaskQueue::IsDone() const
{
	return true;
}



void TaskQueue::ThreadLoop() noexcept
{
}
