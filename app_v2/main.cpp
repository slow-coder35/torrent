#include "torrent_client.h"

#include <exception>
#include <iostream>
#include <string>

int main(int argc, char* argv[])
{
    if (argc > 2) {
        std::cerr << "Usage: " << argv[0] << " [file.torrent]\n";
        return 2;
    }

    std::string path = argc == 2 ? argv[1] : "BigBuckBunny_124_archive.torrent";
    try {
        torrent_client client;
        client.download(path);
    } catch (const std::exception& error) {
        std::cerr << "Download failed: " << error.what() << '\n';
        return 1;
    }

    return 0;
}
