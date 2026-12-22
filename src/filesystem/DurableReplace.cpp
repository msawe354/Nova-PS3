#include "filesystem/DurableReplace.hpp"
#include <system_error>
#ifdef _WIN32
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#else
#include <cerrno>
#include <fcntl.h>
#include <unistd.h>
#endif

namespace nova {
namespace fs=std::filesystem;
namespace {
#ifdef _WIN32
[[noreturn]] void win_error(DWORD error) {
    throw std::system_error(static_cast<int>(error),std::system_category(),"NOVA cache checkpoint");
}
#else
void sync_path(const fs::path& path,int flags) {
    int fd;
    do {fd=::open(path.c_str(),flags|O_CLOEXEC);} while(fd<0 && errno==EINTR);
    if(fd<0) throw std::system_error(errno,std::generic_category(),"open NOVA cache checkpoint");
    int rc;
    do {rc=::fsync(fd);} while(rc<0 && errno==EINTR);
    const int error=rc<0?errno:0;
    const int close_result=::close(fd);
    if(error || close_result<0)
        throw std::system_error(error?error:errno,std::generic_category(),"sync NOVA cache checkpoint");
}
#endif
}
void durable_replace(const fs::path& staged,const fs::path& destination) {
#ifdef _WIN32
    const auto file=CreateFileW(staged.c_str(),GENERIC_WRITE,FILE_SHARE_READ,nullptr,OPEN_EXISTING,
                                FILE_ATTRIBUTE_NORMAL,nullptr);
    if(file==INVALID_HANDLE_VALUE) win_error(GetLastError());
    const DWORD error=FlushFileBuffers(file)?ERROR_SUCCESS:GetLastError();
    const auto closed=CloseHandle(file);
    if(error) win_error(error);
    if(!closed) win_error(GetLastError());
    if(!MoveFileExW(staged.c_str(),destination.c_str(),MOVEFILE_REPLACE_EXISTING|MOVEFILE_WRITE_THROUGH))
        win_error(GetLastError());
#else
    sync_path(staged,O_WRONLY);
    fs::rename(staged,destination);
    // Staging is inside the archive's private sibling lock directory. Complete
    // both directory updates, including relative archive names with no parent.
    auto parent=destination.parent_path();
    if(parent.empty()) parent=".";
    sync_path(parent,O_RDONLY|O_DIRECTORY);
    sync_path(staged.parent_path(),O_RDONLY|O_DIRECTORY);
#endif
}
}
