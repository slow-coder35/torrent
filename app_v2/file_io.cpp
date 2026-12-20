#include"file_io.h"
#include "torrent_session.h"
#include <cerrno>


 std::string fetch_torrent_file(const std::string& path){
    std::ifstream file(path,std::ios::binary);

    if(!file){
        throw std::runtime_error("could not open file\n");
    }
    
    file.seekg(0,std::ios::end);
    size_t size=file.tellg();
    file.seekg(0,std::ios::beg);

    std::string data;
    data.resize(size);
    file.read(data.data(),size);
    file.close();
    return data;

}

 int create_placeholder_file(torrent_session* t){
    auto& metadata=t->metadata;
    if(metadata->multifile());
    int fd = open(metadata->name().c_str(), O_CREAT | O_RDWR, 0644);
    if(fd<0){
        throw std::runtime_error ("could not get file placceholders\n");
    }
    ftruncate64(fd,metadata->total_size());
    return fd;
}


bool file_manager::read_piece(uint32_t piece, std::string& buffer) const
{
    uint64_t offset = uint64_t{piece} * t->metadata->piece_length();
    size_t copied = 0;

    for (const auto& f : files) {
        if (offset >= f.end) continue;

        while (copied < buffer.size() && offset < f.end) {
            const auto length = std::min<uint64_t>(buffer.size() - copied, f.end - offset);
            const auto count = pread(f.filefd, buffer.data() + copied, length, offset - f.begin);
            if (count < 0 && errno == EINTR) continue;
            if (count <= 0) return false;
            copied += count;
            offset += count;
        }

        if (copied == buffer.size()) return true;
    }

    return copied == buffer.size();
}

    int file_manager::write_piece(uint32_t piece, const std::vector<char> &buffer)
    {
        uint64_t piece_begin = static_cast<uint64_t>(piece) * t->metadata->piece_length();
        uint64_t written = 0;

        for (auto &f : files)
        {
            uint64_t current = piece_begin + written;

            // file is before current write position
            if (current >= f.end)
                continue;

            // nothing left to write
            if (written >= buffer.size())
                break;

            uint64_t file_offset = current - f.begin;

            uint64_t remaining_file = f.size - file_offset;
            uint64_t remaining_piece = buffer.size() - written;

            uint64_t length = std::min(remaining_file, remaining_piece);

            size_t ret=f.write(buffer.data()+written,length,file_offset);
            if(ret!=static_cast<size_t>(length)) return -1;

            written += length;
        }

        return (written == buffer.size()) ? 0 : -1;
    }


