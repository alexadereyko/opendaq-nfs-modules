/*
 * Keeps requests that change the tree apart from all the others, which go on in parallel.
 *
 * openDAQ locks components one by one, and removing a component takes these locks in the opposite order to reading or
 * connecting it: in parallel they could wait for each other forever.
 */
#pragma once
#include <mutex>
#include <shared_mutex>

namespace daq::nfs
{

class TreeLock
{
public:
    // Not recursive: a thread that holds one must not ask for another
    std::shared_lock<std::shared_mutex> use()
    {
        std::scoped_lock turn(gate);
        return std::shared_lock(tree);
    }

    std::unique_lock<std::shared_mutex> change()
    {
        std::scoped_lock turn(gate);  // newcomers wait here, so that a stream of reads cannot hold a change up
        return std::unique_lock(tree);
    }

private:
    std::mutex gate;
    std::shared_mutex tree;
};

}
