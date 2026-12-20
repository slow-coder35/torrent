#pragma once

#define MAX_EVENTS 50

#include <memory>
#include <sys/epoll.h>
#include <thread>
#include <array>
#include <map>
#include <unordered_map>
#include "peerconnection.h"
#include <queue>
#include "misc.h"
#include <mutex>

struct command
{

    CommandType type;
    std::unique_ptr<peerconnection> peer_connection;
};

class worker
{
public:
    worker()
    {
        epoll_fd = epoll_create1(0);
    }
    ~worker()
    {
        close(epoll_fd);
        stop();
    }

    int count()
    {
        return connection_count.load();
    }



    void run_worker()
    {

        while (running)
        {
            process_commands();

            std::array<epoll_event, MAX_EVENTS> events;
            int n = epoll_wait(epoll_fd, events.data(), events.size(), 1);

            for (int i = 0; i < n; i++)
            {
                int sock_fd = events[i].data.fd;
                auto it = connected_peers.find(sock_fd);
                
                if(it==connected_peers.end()) {
                    // a poissibility rn have to figure it out
                    continue;
                }

                const auto flags = events[i].events;
                if (flags & EPOLLIN) {
                    it->second->on_recv();
                }

                if (!it->second->disconnected() &&
                    !(flags & (EPOLLERR | EPOLLHUP | EPOLLRDHUP)) &&
                    (flags & EPOLLOUT)) {
                    it->second->flush_send_buffer();
                }

                if (it->second->disconnected() ||
                    (flags & (EPOLLERR | EPOLLHUP | EPOLLRDHUP))) {
                    epoll_ctl(epoll_fd, EPOLL_CTL_DEL, sock_fd, nullptr);
                    connected_peers.erase(it);
                    --connection_count;
                }
            }

            for (auto& entry : connected_peers) {
                entry.second->request_piece();
            }

        }
    }


    void start()
    {
        thread_ = std::thread(&worker::run_worker, this);
    }

    void join()
    {
        thread_.join();
    }

    void stop()
    {
        running = false;
    }

    void add_to_queue(command current)
    {   
        std::lock_guard<std::mutex> guard(commands_mtx);
        commands.push(std::move(current));
    }

private:
    std::unordered_map<int, std::unique_ptr<peerconnection>> connected_peers; // sock_fd vs peerconnection objects
    std::queue<command> commands;
    std::mutex  commands_mtx;
    std::thread thread_;
    int epoll_fd{-1};

    std::atomic<bool> running{true};
    std::atomic<int> connection_count{0};

    void process_commands()
    {   
        
        while (true)
        {
            command current;
            {
                std::lock_guard<std::mutex> guard(commands_mtx);
                if (commands.empty()) return;
                current = std::move(commands.front());
                commands.pop();
            }
            
            switch (current.type)
            {
            case (CommandType::add):
            {
                // std::cout<<" peer recieved in worker\n";
                
                epoll_event ev{};
                ev.events = EPOLLIN | EPOLLOUT | EPOLLRDHUP;
                ev.data.fd = current.peer_connection->sockfd();
                

                const int fd = current.peer_connection->sockfd();
                if (epoll_ctl(epoll_fd, EPOLL_CTL_ADD, fd, &ev) == -1) {
                    perror("epoll_ctl");
                    break;
                }
                connected_peers.emplace(fd, std::move(current.peer_connection));
                ++connection_count;
                break;
            }

            case (CommandType::disconnect):
            {

                break;
            }
            case (CommandType::shutdown_worker):
            {   
                stop();
                break;
            }
            }
        }
    }
};
