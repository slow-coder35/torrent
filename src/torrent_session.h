#ifndef TORRENTSESSION_H
#define TORRENTSESSION_H
#include "download_config.h"
#define MAX_CONNECTIONS_PER_THREAD 50


#include "torrent.h"
#include "peerconnection.h"
#include "tracker_client.h"
#include"peer_info.h"
#include <mutex>
#include <list>
#include <iomanip>
#include <cmath>
#include <deque>
#include <sstream>
#include"piecemanager.h"
#include <thread>
#include<sys/epoll.h>
#include<array>
#include<map>
#include<memory>
#include<unordered_map>



#include"worker.h"

// struct  piece{

//     uint32_t id;
    
//     bool to_download{true};
//     bool downloaded;
//     bool downloading;
//     bool verifying;

// };

#include "file_io.h"
class bit_f;
class torrent_session;




class torrent_session{
    
    
    
    public:
        torrent_session(std::shared_ptr<torrent> metadata):metadata(metadata),filemanager(metadata->file_list(),this),
            piece_manager(metadata->total_pieces(),metadata,filemanager){
            t=this;
            peer_id=generate_binary_peer_id();
            client=trackerclient(metadata,peer_id);
            // mbitfield.bitfield.resize(metadata->total_pieces());
        }


        void record_download(int fd, uint64_t bytes) {
            {
                std::lock_guard<std::mutex> guard(download_rates_lock);
                downloaded_by_fd[fd] += bytes;
            }
            if (piece_manager.completed_bytes() == metadata->total_size()) {
                torrent_complete.store(true);
            }
        }
        uint32_t downloaded_num{0};  //can change logic for it when i add pause stop force start maybe a function to get the count when required or sstarting a new seession
        
        std::atomic<bool> torrent_complete=false;

        // bit_f mbitfield;
        std::mutex bitfield_lock;    //rename to active pieces others are not needed anymore 

        std::atomic<uint32_t> downloaded_piece_count{0};
        std::mutex active_pieces_lock;

        std::shared_ptr<torrent> metadata;
        std::string peer_id;
        file_manager filemanager;
        piecemanager1 piece_manager;

    //pass it to torrent header for processing and giving out metadata  //donr
        

    //pass i tti tracker_client where the get req is sent  //done
    ////should be handeld by downloadeder or one more level up not sure  //done 

    //write a function to obtain peer_connection and handshake in this file itself


    

    void start(){
        const auto window = download_config::request_window();
        std::clog << "[+0s] Block size: " << download_config::block_bytes
                  << " bytes | Request window: " << window
                  << " | Max in flight per peer: "
                  << uint64_t{window} * download_config::block_bytes << " bytes\n";

        const auto existing = piece_manager.verify_existing_pieces();
        std::clog << "Startup check: " << existing << '/' << metadata->total_pieces()
                  << " pieces verified on disk\n";

        if (existing == metadata->total_pieces()) {
            torrent_complete.store(true);
            return;
        }

        get_clients();
        epoll_fd = epoll_create1(0);
        if (epoll_fd == -1) {
            throw std::runtime_error("Unable to create the connection poller");
        }
        worker0.start();
        worker1.start();
        monitor_thread = std::thread(&torrent_session::speed_monitor, this);

        get_connections1();
   
    }


    // void keep_downloading(){
    //     while(!t->torrent_complete){
    //     }
        
    // }



    // int get_connections(){
    //     int i=0;
    //     for (auto p : client.peer_list){
    //         std::cout <<"ip:"<<p.ip<<'\n' <<"\n";   //log lines nothing of value
    //         peerconnection temp(p,metadata,t);
    //         if(temp.connect()) {peer_connections.push_back(std::move(temp));i++;
    //             std::cout<<" is connected\n";
    //         // temp.communication();
    //         }

    //     }
    //     connections=i;
    //     return i;
    // }

    void get_connections1(){
        //make it 100 at a time
    
        std::vector<epoll_event> events;
        events.resize(100);
        int client_idx{0};

        while(!t->torrent_complete){


        for(int i=client_idx;i<client.peer_list.size() && i < client_idx+100 ;i++){
            auto p = std::make_unique<peerconnection>(client.peer_list[i], metadata, t);
            p->connect();

            epoll_event ev{};
            if(p->status==ConnectStatus::FAILED){
                continue;
            }
            else if(p->status==ConnectStatus::IN_PROGRESS){
                ev.events=EPOLLOUT;
                ev.data.fd=p->sockfd();

            //add to my watch list and create a array for epoll aswell 
            epoll_ctl(epoll_fd,EPOLL_CTL_ADD,p->sockfd(),&ev);
            peer_connections.emplace(p->sockfd(),std::move(p));
            }


            else{
            p->send_handshake(t->peer_id);

                            command current;
                            current.type = CommandType::add;
                            epoll_ctl(epoll_fd, EPOLL_CTL_DEL, p->sockfd(), nullptr);
                            current.peer_connection = std::move(p);

                            if (worker0.count() == worker1.count() && worker1.count() == MAX_CONNECTIONS_PER_THREAD)
                            {
                                // prune some inactive threads
                            }

                            if (worker0.count() <= worker1.count())
                            {
                                worker0.add_to_queue(std::move(current));
                            }
                            else
                            {
                                worker1.add_to_queue(std::move(current));
                            }
                           
                            
            }

        }

        client_idx+=std::min(100,static_cast<int>(client.peer_list.size())-client_idx+1);
        // std::array<epoll_event,100> events;   //for now lets go with vectors
        
        //vector for now


        int n=epoll_wait(epoll_fd, events.data(), events.size(), 100);

        for(int i=0;i<n;i++){
            int fd=events[i].data.fd;        //socketfd
            auto it = peer_connections.find(fd);
            if(it==peer_connections.end()) continue;
            if(it->second->status==ConnectStatus::IN_PROGRESS){
                int error=0;
                socklen_t len=sizeof(error);
                if(getsockopt(fd,SOL_SOCKET,SO_ERROR,&error,&len)<0 || error!=0){
                    //getsockopt failed
                    peer_connections.erase(it);
                    continue;
                }
            
                //succeded atp now add with epollin the tcp syn ack is done here 

                it->second->status=ConnectStatus::CONNECTED;
                it->second->send_handshake(t->peer_id);
            }


            epoll_ctl(epoll_fd, EPOLL_CTL_DEL, it->second->sockfd(), nullptr);
                auto peer=std::move(it->second);
                peer_connections.erase(it);

                command current;
                current.type = CommandType::add;
                current.peer_connection = std::move(peer);

                if(worker0.count()==worker1.count() && worker1.count()==MAX_CONNECTIONS_PER_THREAD){
                    //prune some inactive threads 
                }

                if(worker0.count()<=worker1.count()  ){
                    worker0.add_to_queue(std::move(current));
                }
                else{
                    worker1.add_to_queue(std::move(current));
                }
            
        }
    }

}






    void wait_to_finish()
    {
        if (monitor_thread.joinable()) {
            worker0.stop();
            worker1.stop();
            worker0.join();
            worker1.join();
            monitor_thread.join();
            peer_connections.clear();
            close(epoll_fd);
            epoll_fd = -1;
        }

        std::clog << "Download complete | " << metadata->total_pieces()
                  << " pieces verified | " << piece_manager.completed_bytes()
                  << " bytes verified on disk\n";
    }

    void get_clients(){
        client.get_peer_list();
    }

    //iterate the vector add features so that it can download and upload stuff 
    //use network.h and downloadmanager.h to comlete the task 
    //now pass the buffer once over to write file from peerconnection for every request 

    
    std::atomic<int> total_downloaded_pieces{0};
    private:
    
    std::unordered_map<int,std::unique_ptr<peerconnection>> peer_connections;
    trackerclient client;
    torrent_session *t;
    int connections;
    std::list<std::thread> threads;
    worker worker0,worker1;
    int count0{0},count1{0};
    int epoll_fd{-1};
    std::thread monitor_thread;
    


    int next_client_index=0;




    std::mutex download_rates_lock;
    std::map<int, uint64_t> downloaded_by_fd;

    void speed_monitor()
    {
        using Clock = std::chrono::steady_clock;
        const auto started = Clock::now();
        auto previous = started;
        std::deque<std::pair<uint64_t, double>> recent_samples;

        while (!torrent_complete) {
            std::this_thread::sleep_for(std::chrono::seconds(1));

            std::map<int, uint64_t> sample;
            {
                std::lock_guard<std::mutex> guard(download_rates_lock);
                sample.swap(downloaded_by_fd);
            }

            const auto now = Clock::now();
            const double seconds = std::chrono::duration<double>(now - previous).count();
            previous = now;

            uint64_t bytes = 0;
            for (const auto& entry : sample) {
                bytes += entry.second;
            }

            const double kib_per_second = 1.0 / (1024.0 * seconds);
            std::ostringstream line;
            line << std::fixed << std::setprecision(1)
                 << "[+" << std::chrono::duration<double>(now - started).count()
                 << "s] Download: " << bytes * kib_per_second << " KiB/s"
                 << " | " << sample.size() << " sending peers";
            for (const auto& [fd, peer_bytes] : sample) {
                line << " | FD " << fd << ": " << peer_bytes * kib_per_second << " KiB/s";
            }
            recent_samples.emplace_back(bytes, seconds);
            if (recent_samples.size() > 10) {
                recent_samples.pop_front();
            }

            uint64_t recent_bytes = 0;
            double recent_seconds = 0;
            for (const auto& [sample_bytes, duration] : recent_samples) {
                recent_bytes += sample_bytes;
                recent_seconds += duration;
            }

            const auto total = metadata->total_size();
            const auto remaining = total - std::min(total, piece_manager.completed_bytes());
            if (remaining == 0) {
                line << " | ETA 0s";
            } else if (recent_bytes == 0) {
                line << " | ETA --";
            } else {
                const auto eta = static_cast<uint64_t>(std::ceil(
                    static_cast<double>(remaining) / recent_bytes * recent_seconds));
                line << " | ETA " << eta / 3600 << 'h' << ' '
                     << (eta / 60) % 60 << 'm' << ' ' << eta % 60 << 's';
            }
            std::clog << line.str() << '\n';
        }
    }

};



#endif