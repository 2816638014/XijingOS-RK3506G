#pragma once
#include <atomic>
#include <cstdint>
#include <sys/mman.h>
#include <sys/socket.h>
#include <sys/prctl.h>
#include <sys/wait.h>
#include <sys/stat.h>
#include <sys/resource.h>
#include <unistd.h>
#include <fcntl.h>
#include <cstring>
#include <string>
#include <vector>
#include <algorithm>
#include <chrono>
#include <cstdio>
namespace rkcloud {
#ifdef GLASS_STARRAIL
constexpr bool rail=true;
#else
constexpr bool rail=false;
#endif
constexpr auto gameId=rail?"hkrpg":"hk4e";
constexpr auto vault=rail?"/userdata/.glass-rail-session":"/userdata/.glass-cloud-session";
constexpr auto devicePath=rail?"/userdata/.glass-rail-device":"/userdata/.glass-cloud-device";
constexpr auto statusPath=rail?"/run/glass-rail.status":"/run/glass-cloud.status";
constexpr auto statsPath=rail?"/run/glass-rail.stats":"/run/glass-cloud.stats";
constexpr unsigned vaultUid=rail?65062:65061;
struct Contacts {
    char type='M';
    uint8_t count=0;
    struct Point{uint16_t id,x,y;} pt[5]{};
};
struct Frame { int width,height; uint32_t argb[480*854]; };
struct Shared {
    std::atomic<int> held{-1}, ready{-1};
    char device[37]{};
    std::atomic<unsigned> packets{},gaps{},skips{},recovered{},late{},bitrate{};
    std::atomic<unsigned> width{},height{},received{},decoded{},published{},shown{},audio{},damage{},overrun{},errors{},rga{},lanes{},touches{};
    std::atomic<unsigned> audioDrop{},concealed{},xrun{},udp{},rtp{},rejected{},invalid{},audioRx{};
    std::atomic<unsigned> fingers{},samples{},saturated{},rateError{};
    Frame frame[3];
};
static_assert(std::atomic<int>::is_always_lock_free);
inline int64_t clockms(){return std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now().time_since_epoch()).count();}
inline bool emit(int fd,const std::string&s){return send(fd,s.data(),s.size(),MSG_DONTWAIT|MSG_NOSIGNAL)==(ssize_t)s.size();}
}
