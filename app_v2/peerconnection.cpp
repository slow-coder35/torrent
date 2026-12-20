

#include <algorithm>
#include <cstdlib>
#include <string>
#include <vector>

#include "torrent.h"
#include "peerconnection.h"
#include "torrent_session.h"
#include<cassert>

peerconnection::~peerconnection()
{   

    for (const auto& [piece, block] : pending_blocks) {
        t->piece_manager.release_block(block, piece);
    }
    for (uint32_t i = 0; i < pbitfield.bitfield.size(); ++i) {
        if (pbitfield.has(i)) {
            t->piece_manager.remove(i);
        }
    }
    if (sock_fd >= 0) {
        close(sock_fd);
    }

}

// get a piece in our bitfeild




void peerconnection::connect()
{ 

auto result = connect_to_host_non_blocking(p);
    status=result.status;
    sock_fd=result.sockfd;
}





bool peerconnection::is_alive()
{
    return alive_;
}




bool peerconnection::recieve_handshake()
{
    std::string reply;
    int recv_status = recv_s(sock_fd, reply, 68);
    if (recv_status != 68)
    {
        disconnected_ = true;
        return false;
    }

    if (reply.substr(28, 20) != torr->info_hash())
    {
        disconnected_ = true;
        return false;
    }
    p.id = reply.substr(48, 20);
        alive_ = true;
    return true;
}



void peerconnection::send_handshake(const std::string &self_peer_id)
{
    // send the handshake message recieve the message if successful connect it and return the peerconnection
    if (sock_fd == -1)
    {
        return ;
    }
    // std::cout << "queing b torrent handshake\n";
    // handshake.push_back(19);            // 0x13
    // handshake += "BitTorrent protocol"; // 19 bytes
    // handshake.append(8, '\0');          // 8 zero bytes
    // handshake += torr->info_hash();     // 20 bytes
    // handshake += self_peer_id;          // 20 bytes

    writer handshake;
    handshake.write_8(19);
    handshake.write_str("BitTorrent protocol");
    handshake.write_64(0);
    handshake.write_str(torr->info_hash());
    handshake.write_str(self_peer_id);

    pending_messages msg;
    msg.data=handshake.value();
    msg.sent=0;
    msg.process="sendhandshake";
    {
    std::lock_guard<std::mutex> guard(send_que_mtx);
    send_queue.push_back(msg);
    
    }
}


void peerconnection::on_recv()
{

    while (true)
    {   

        if (!handshake && buf.size() >= 68) {
            if (buf.substr(28, 20) != torr->info_hash()) {
                disconnected_ = true;
                return;
            }
            p.id = buf.substr(48, 20);
            buf.erase(0, 68);
            alive_ = true;
            handshake = true;
        }

        if (handshake && buf.size() >= 4)
        {

            uint32_t len;
            std::memcpy(&len, buf.data(), 4);
            len = ntohl(len);

            // Do we have the whole message?
            if (buf.size() - 4 >= len)
            {
                std::string msg = buf.substr(4, len);

                // Remove the processed message from the buffer
                buf.erase(0, size_t{4} + len);

                process_message(msg);

                // another complete message
                continue;
            }
        }

        // Need more bytes
        std::array<char,16384> temp;
        int n = recv(sock_fd, temp.data(),temp.size(), 0);
        

        if (n == 0)
        {
            // Peer closed the connection
            disconnected_ = true;
            alive_ = false;
            
            // close the connection
            break;
            //destroy the threadaswell

        }
        else if (n == -1 && (errno == EAGAIN || errno == EWOULDBLOCK))
        {
            // nothing more rn consume the stream then push the message back
            break;
        }
        else if (n == -1)
        {
            // close the peer
            if (errno == EINTR) continue;
            perror("recv");
            disconnected_ = true;
            alive_=false;
            break;
        }

        buf.append(temp.data(), n);
    }
}

void peerconnection::process_message(const std::string &msg)
{
    if (msg.empty())
        return; // keep alive
    unsigned char id = msg[0];

    switch (id)
    {
    case 0:
        recieve_choke();
        break; // done
    case 1:
        recieve_unchoke();
        break; // unchoke   //done
    case 2:
        recieve_intrested();
        break; // intrested  done
    case 3:
        recieve_not_intrested();
        break; // not intrested   //done
    case 4:
        recieve_have(msg);
        break; // have         //done
    case 5:
        recieve_bitfeild(msg);
        break; // bitfeild              //done
    case 6:
        recieve_request(msg);
        break; // request                //still have to implement upload logic
    case 7:
        recieve_peice(msg);
        break; // done
    case 8:
        recieve_cancel(msg);
        break; // camcel //idk what to do
    }
}

// when we recieve a messsage or send a message this thing handles the stuff related to it

void peerconnection::recieve_choke()
{
    pchoking = true;
}

void peerconnection::recieve_unchoke()
{
    pchoking = false;
    // std::cout << "recieved unchoke\n";
    request_piece();
}

void peerconnection::recieve_intrested()
{
    pintrested = true;
}

void peerconnection::recieve_not_intrested()
{
    pintrested = false;
}

void peerconnection::recieve_bitfeild(const std::string &msg)
{
    if (msg.size() - 1 != (uint64_t{torr->total_pieces()} + 7) / 8) return;

    pbitfield.bitfield.resize(torr->total_pieces());

    // std::cout << "bitfield is recieved: "<<sock_fd<<std::endl;

    for (uint32_t i = 0; i < torr->total_pieces(); i++)
    {
        int byte = i / 8;
        int bit = 7 - (i % 8);

        bool has_piece = msg[1 + byte] & (1 << bit);
        if (has_piece && !pbitfield.has(i)) {
            pbitfield.set(i);
            t->piece_manager.add(i);
        }
    }
    // compare our bitfeilds and set mintrested if he has peices we dont have

    // std::cout << msg.size() << '\n';
    mintrested = (!t->torrent_complete);

    writer intrested_msg;
    intrested_msg.write_32(1);
    intrested_msg.write_8(2);
    pending_messages temp;
    temp.add(intrested_msg);
    temp.process="intrested msg ";
    // send_all(sock_fd, {intrested_msg.value().begin(),intrested_msg.value().end()});

    {
        std::lock_guard<std::mutex> guard(send_que_mtx);
        send_queue.push_back(temp);
    }
}

void peerconnection::recieve_have(const std::string &msg)
{

    if (msg.size() != 5) return;
    uint32_t piece_index;
    std::memcpy(&piece_index, msg.data() + 1, sizeof(piece_index));
    piece_index = ntohl(piece_index);
    if (piece_index >= torr->total_pieces()) return;
    pbitfield.bitfield.resize(torr->total_pieces());
    if (!pbitfield.has(piece_index)) {
        pbitfield.set(piece_index);
        t->piece_manager.add(piece_index);
    }
}

void peerconnection::recieve_request(const std::string &msg)
{
    // change the msg and start sending data
    uint32_t piece_no;
    memcpy(&piece_no, msg.data() + 1, 4);
    piece_no = ntohl(piece_no);
    uint32_t offset;
    memcpy(&offset, msg.data() + 5, 4);
    offset = ntohl(offset);
    uint32_t block_length;
    memcpy(&offset, msg.data() + 9, 4);
    block_length = ntohl(block_length);

    // send chunk after finding it in the file
}


void peerconnection::request_piece()
{
    if (!handshake || disconnected_ || pchoking || pbitfield.bitfield.empty() ||
        t->torrent_complete) return;

    const auto request_limit = download_config::request_window();
    static const bool trace_window = std::getenv("TORRENT_TRACE_WINDOW") != nullptr;

    if (trace_window) {
        const auto now = std::chrono::steady_clock::now();
        if (now - last_window_sample >= std::chrono::seconds(1)) {
            last_window_sample = now;
            std::clog << "FD[" << sock_fd << "] pending before refill "
                      << pending_blocks.size() << '/' << request_limit << '\n';
        }
    }

    while (pending_blocks.size() < request_limit) {
        const auto reservation = t->piece_manager.get_block(pbitfield);
        if (!reservation) break;

        const auto [piece, block] = *reservation;
        pending_blocks.insert(*reservation);

        const uint32_t begin = block * download_config::block_bytes;
        const uint64_t offset = uint64_t{piece} * torr->piece_length() + begin;
        const auto length = std::min<uint64_t>({download_config::block_bytes,
            torr->piece_length() - begin, torr->total_size() - offset});

        writer message;
        message.write_32(13);
        message.write_8(6);
        message.write_32(piece);
        message.write_32(begin);
        message.write_32(length);
        pending_messages msg;
        msg.add(message);

        std::lock_guard<std::mutex> guard(send_que_mtx);
        send_queue.push_back(std::move(msg));
    }
}

void peerconnection::recieve_peice(const std::string &msg)
{
    if (msg.size() < 9) return;

    uint32_t piece, begin;
    std::memcpy(&piece, msg.data() + 1, 4);
    std::memcpy(&begin, msg.data() + 5, 4);
    piece = ntohl(piece);
    begin = ntohl(begin);
    if (begin % download_config::block_bytes != 0) return;

    const auto pending = pending_blocks.find({piece, begin / download_config::block_bytes});
    if (pending == pending_blocks.end()) return;

    const uint64_t offset = uint64_t{piece} * torr->piece_length() + begin;
    const auto length = std::min<uint64_t>({download_config::block_bytes,
        torr->piece_length() - begin, torr->total_size() - offset});
    if (msg.size() - 9 != length) return;

    t->piece_manager.write_to_piece(msg, piece, begin);
    pending_blocks.erase(pending);
    t->record_download(sock_fd, length);
}

void peerconnection::recieve_cancel(const std::string &msg)
{
    return;
}



void peerconnection::flush_send_buffer(){

    std::lock_guard<std::mutex> guard(send_que_mtx);

    while(true){
    if(send_queue.empty()) return;
    auto& curr=send_queue.front();
    
    int s=send(sock_fd, curr.data.data()+curr.sent, curr.data.size()-curr.sent, MSG_NOSIGNAL);
    if(s==-1){
        if(errno==EAGAIN || errno==EWOULDBLOCK){
        return ;
        }
        else {
            if (errno == EINTR) continue;
            disconnected_ = true;
            return;
        }

    }
    curr.sent+=s;
    if(curr.sent==curr.data.size()){
        send_queue.pop_front();
    }

    }

}
