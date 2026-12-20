#ifndef PIECEMANAGER_H
#define PIECEMANAGER_H
#include "download_config.h"

#include<cstdint>
#include <atomic>
#include <vector>
#include <mutex>
#include "networking.h"
#include "misc.h"
#include <queue>
#include <set>
#include <mutex>
#include<deque>
#include <unordered_map>

#include "file_io.h"


// #include "peerconnection.h"



    enum status{
        to_request,
        requested,
        recieved
    };

    struct blockinfo{
        status stat{to_request};
    };




class blockmanager{
    public:
    blockmanager(uint32_t piece_size){
        block_count = (uint64_t{piece_size} + download_config::block_bytes - 1) /
                      download_config::block_bytes;
        bitfield.resize(block_count);
    }
    int recieved_count=0;
    uint32_t block_count;
    int current_index=0;//future implementation we can introduce a running index but that complicates the retries let stick to the current version
    std::mutex mtx;

   int get_next_block(){
        //just a queue for now which is next 

            std::lock_guard<std::mutex> guard(mtx);
            std::lock_guard<std::mutex> lock(retry_mutex);

            uint32_t index;
            //retry the not done or failed blocks

            if(!retry_blocks.empty()){
                index=retry_blocks.front();
                
                retry_blocks.pop_front();
            } 


        else {
        //noting to offer by the pbitfield
        if(current_index>= bitfield.size()){
        return  -1;
        }
        //when pbitfield has something to offer 
        index=current_index++;
    }

        bitfield[index].stat = status::requested;
        return static_cast<int>(index);

    }

    void release(uint32_t i){
        std::lock_guard<std::mutex> guard(mtx);
        std::lock_guard<std::mutex> guard1(retry_mutex);
        if(bitfield[i].stat==status::requested){
            bitfield[i].stat=status::to_request;
         retry_blocks.push_back(i);

        }
    }


    void mark_block(int i){
        if(bitfield[i].stat==status::recieved){
            return;
        }
        bitfield[i].stat=status::recieved;
        recieved_count++;
    }
    private:
        std::vector<blockinfo> bitfield{status::to_request};
        std::deque<uint32_t> retry_blocks;
        std::mutex retry_mutex;


    
};





class activepiece{
    public:
        activepiece(uint32_t id,uint32_t piece_length,std::string expected_hash):id(id),block_manager(piece_length),piece_length(piece_length),expected_hash(expected_hash){
            buffer.resize(piece_length);
        }
        // std::mutex mtx;
        // std::mutex piece_mutex;  not required rn as one piece handeld be one thread but in fufture if blocks can be requested to differnt peers it will be necessary
        uint32_t id;//not required 
        blockmanager block_manager;
        std::string expected_hash;

        uint32_t piece_length;//lonly changes if its the last block of the piece  request 
        std::vector<char> buffer;
        

        bool write_to_piece(const std::string& msg,uint32_t begin){


            memcpy(buffer.data()+begin,msg.data()+9,msg.length()-9);
            {
                std::lock_guard<std::mutex> guard(block_manager.mtx);
                int block_idx= begin/download_config::block_bytes;
                block_manager.mark_block(block_idx);
            
            if(block_manager.recieved_count==block_manager.block_count){
                return true;

            }
            return false;
        }
        }

        int try_reserve_block(){
            return block_manager.get_next_block();
        }

        std::string hash() const {     
                return sha1_hash(std::string (buffer.begin(),buffer.end()));
            }

};




class piecemanager1{
    public:
        piecemanager1(uint32_t piece_count, std::shared_ptr<torrent> metadata,file_manager& filemanager):metadata(metadata),filemanager(filemanager)
        {
            mbitfield.bitfield.resize(piece_count);
        }

    //add to scheduler

    uint64_t completed_bytes() const {
        return verified_bytes.load(std::memory_order_relaxed);
    }

    // Runs before the peer workers start.
    uint32_t verify_existing_pieces() {
        uint32_t verified_count = 0;
        uint64_t total_verified = 0;
        uint64_t remaining = metadata->total_size();
        std::string buffer;

        for (uint32_t piece = 0; piece < mbitfield.bitfield.size(); ++piece) {
            const auto length = std::min(remaining, metadata->piece_length());
            remaining -= length;
            buffer.resize(length);

            if (filemanager.read_piece(piece, buffer) &&
                sha1_hash(buffer) == metadata->sha1_piece(piece)) {
                mbitfield.set(piece);
                total_verified += length;
                ++verified_count;
            }
        }

        verified_bytes.store(total_verified, std::memory_order_relaxed);
        return verified_count;
    }

    //io part
    void write_to_piece(const std::string& msg,uint32_t piece,uint32_t begin){ 
        std::lock_guard<std::mutex> bitfield_guard(bitfield_lock);
        std::lock_guard<std::mutex> active_guard(active_pieces_lock);

        if(active_pieces.at(piece).write_to_piece(msg,begin)){
            //verify the hash
            if(active_pieces.at(piece).hash()!=active_pieces.at(piece).expected_hash){
                 mbitfield.unset(piece);
                 active_pieces.erase(piece);
                 return;

            }

            //set_mbitfield
            
            //send it to file_io
            if(filemanager.write_piece(piece,active_pieces.at(piece).buffer)==0){
                mbitfield.set(piece);
                verified_bytes.fetch_add(active_pieces.at(piece).buffer.size(),
                                        std::memory_order_relaxed);
            }
            else{
                mbitfield.unset(piece);
            }
            active_pieces.erase(piece);

        }

    }




    //block mangager
    

    std::optional<std::pair<uint32_t ,uint32_t>> get_block(bit_f& pbitfield){
            //search in the unordered map using piece_id as first name 
            //iterate its block manager and get the block to be asked and its where abouts 
            uint32_t piece_id;
            std::scoped_lock lock(bitfield_lock);
            std::lock_guard<std::mutex> lock_guard(active_pieces_lock);
            std::lock_guard<std::mutex> lock_guard1(scheduler_lock);
            //iterate activepiece to ask a block that is not being asked 
            for(auto& [piece_id,active] : active_pieces ){
                if(!pbitfield.has(piece_id)){
                    continue;
                }
                if(const int block_id = active.block_manager.get_next_block() ; block_id>=0){
                    return std::pair<uint32_t,uint32_t>{static_cast<uint32_t>(piece_id),static_cast<uint32_t>(block_id)};
                }
            }

            //piece not in the active pieces 
            const int selected =decide_piece(pbitfield);
            
            if(selected==-1){
                return std::nullopt;
            }

           piece_id = static_cast<uint32_t> (selected);



            //add it to the active pieces
            const uint64_t nominal_length = metadata->piece_length();
            const uint64_t piece_start = uint64_t{piece_id} * nominal_length;
            const uint64_t remaining = metadata->total_size() - piece_start;
            const auto actual_length =static_cast<uint32_t>(std::min(nominal_length, remaining));

            add_to_active_piece(piece_id, actual_length);
            mbitfield.bitfield[piece_id].status =piece::downloading;

            return  std::pair<uint32_t ,uint32_t>{piece_id,
                static_cast<uint32_t>(active_pieces.at(piece_id).block_manager.get_next_block())};
            //if(block_id < 0) ; //handle condition the block has finished downloading 
        }
    


    void release_block(uint32_t i,uint32_t piece_id){
        std::lock_guard<std::mutex> guard(active_pieces_lock);
        auto active = active_pieces.find(piece_id);
        if (active != active_pieces.end()) {
            active->second.block_manager.release(i);
        }
    }

    


    //schudeler part 

    //adding to the scheduler (count)
    void add(uint32_t piece_id){
            std::lock_guard<std::mutex> lock_guard(scheduler_lock);
            if(scheduler.count({mbitfield.bitfield[piece_id].frequency,piece_id})){
                scheduler.erase({mbitfield.bitfield[piece_id].frequency,piece_id});
            }
             mbitfield.bitfield[piece_id].frequency++;
            scheduler.insert({{mbitfield.bitfield[piece_id].frequency,piece_id}});
    }


    /// removing from the scheduler (count) 
    void remove(uint32_t piece_id){

            std::lock_guard<std::mutex> lock_guard(scheduler_lock);

                    if(scheduler.count({mbitfield.bitfield[piece_id].frequency,piece_id})){
                scheduler.erase({mbitfield.bitfield[piece_id].frequency,piece_id});
            }
             mbitfield.bitfield[piece_id].frequency--;
            scheduler.insert({{mbitfield.bitfield[piece_id].frequency,piece_id}});
    }



    std::mutex scheduler_lock;

    private:
        std::mutex active_pieces_lock;
        

        //always lock activepieces first then scheduler_lock

        std::unordered_map<int,activepiece> active_pieces;
        std::set<std::pair<uint32_t ,uint32_t>> scheduler;
        uint32_t piece_length;

        std::shared_ptr<torrent> metadata;
        bit_f mbitfield;
        std::mutex bitfield_lock;
        file_manager& filemanager;
        std::atomic<uint64_t> verified_bytes{0};




    int  decide_piece( bit_f& pbitfield){

        //iterate activepiece first if something of them is missing a block ask that block 

            for(auto it=scheduler.begin();it!=scheduler.end(); it++){
                uint32_t piece_idx=it->second;
                if(mbitfield.bitfield[piece_idx].status==piece::to_download  && 
                    pbitfield.has(piece_idx)){
                        return piece_idx;
                    }

            }
            return -1;
    }

    void add_to_active_piece(uint32_t piece_id,uint32_t piece_length){
        //mutex activepieces already is done by the active piece so no mutex needed here 

        //find ppiece dont replace if already there 
        active_pieces.try_emplace(piece_id,piece_id,piece_length,hsh(piece_id));               //move semantics and this is called emplacement (inplace construction c17++)
    }

    std::string hsh(uint32_t piece_id){
        return metadata->sha1_piece(piece_id);
    }

    //at a time just check which piece is bening scheduld to it so for a block manager 


};






















#endif
