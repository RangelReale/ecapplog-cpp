#pragma once

#include <queue>
#include <mutex>
#include <condition_variable>

namespace ecapplogcpp
{

// A threadsafe-queue.
template <class T>
class SafeQueue
{
public:
    SafeQueue(void)
        : q()
        , m()
        , c()
        , closed(false)
    {}

    ~SafeQueue(void)
    {}

    // Remove everything and, if it was closed, open it again.
    void clear()
    {
        std::lock_guard<std::mutex> lock(m);
        while (!q.empty()) q.pop_front();
        closed = false;
    }

    // Stop dequeue from waiting once the queue is empty. What is already there can
    // still be taken.
    void close()
    {
        std::lock_guard<std::mutex> lock(m);
        closed = true;
        c.notify_all();
    }

    bool empty() const
    {
        std::lock_guard<std::mutex> lock(m);
        return q.empty();
    }

    // Add an element to the queue.
    void enqueue(T t)
    {
        std::lock_guard<std::mutex> lock(m);
        q.push_back(t);
        c.notify_one();
    }

    // Add an element to the queue at the top.
    void reenqueue(T t)
    {
        std::lock_guard<std::mutex> lock(m);
        q.push_front(t);
        c.notify_one();
    }

    // Get the "front"-element.
    // If the queue is empty, wait till a element is avaiable. Returns false if the
    // queue is empty and closed.
    bool dequeue(T& val)
    {
        std::unique_lock<std::mutex> lock(m);
        while (q.empty())
        {
            if (closed)
                return false;
            // release lock as long as the wait and reaquire it afterwards.
            c.wait(lock);
        }
        val = q.front();
        q.pop_front();
        return true;
    }

private:
    std::deque<T> q;
    mutable std::mutex m;
    std::condition_variable c;
    bool closed;
};

}
