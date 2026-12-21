#pragma once
#include <sys/socket.h>
#include <unistd.h>
#include <cstring>
#include <sys/file.h>
#include <linux/genetlink.h>
#include <linux/nl80211.h>
#include <net/if.h>
#include <sys/time.h>
namespace rkcloud {
// Use the kernel's existing nl80211 interface. No SSIDs or credentials.
class WifiLatency {
    struct Socket {
        int fd=socket(AF_NETLINK,SOCK_RAW|SOCK_CLOEXEC,NETLINK_GENERIC);
        ~Socket(){ if(fd>=0)close(fd); }
    };
    struct Message {
        nlmsghdr h{};
        genlmsghdr g{};
        char data[128]{};
        Message(int family,int command,int seq,bool ack=false){
            h.nlmsg_len=NLMSG_LENGTH(GENL_HDRLEN); h.nlmsg_type=family;
            h.nlmsg_flags=NLM_F_REQUEST|(ack?NLM_F_ACK:0);h.nlmsg_seq=seq;
            g.cmd=command;g.version=1;
        }
        void add(int kind,const void*src,int len){
            auto a=reinterpret_cast<nlattr*>((char*)this+h.nlmsg_len);
            a->nla_type=kind;a->nla_len=NLA_HDRLEN+len;
            memcpy((char*)a+NLA_HDRLEN,src,len);h.nlmsg_len+=NLA_ALIGN(a->nla_len);
        }
        int request(int fd,int key){
            sockaddr_nl peer{};peer.nl_family=AF_NETLINK;
            if(sendto(fd,this,h.nlmsg_len,0,(sockaddr*)&peer,sizeof peer)!=(int)h.nlmsg_len)return -1;
            alignas(8) char reply[8192];socklen_t len=sizeof peer;
            int n=recvfrom(fd,reply,sizeof reply,0,(sockaddr*)&peer,&len);
            if(n<20||peer.nl_pid!=0)return -1;
            auto hdr=(nlmsghdr*)reply;
            if(hdr->nlmsg_seq!=h.nlmsg_seq||hdr->nlmsg_len>(unsigned)n)return -1;
            if(hdr->nlmsg_type==NLMSG_ERROR){int err;memcpy(&err,reply+NLMSG_HDRLEN,4);return !key&&err==0?0:-1;}
            for(unsigned pos=NLMSG_HDRLEN+GENL_HDRLEN;pos+NLA_HDRLEN<=hdr->nlmsg_len;){
                auto a=(nlattr*)(reply+pos);
                if(a->nla_len<NLA_HDRLEN||pos+a->nla_len>hdr->nlmsg_len)break;
                int z=a->nla_len-NLA_HDRLEN;
                if(a->nla_type==key&&(z==2||z==4)){
                    int result=0;memcpy(&result,reply+pos+NLA_HDRLEN,z);return result;
                }
                pos+=NLA_ALIGN(a->nla_len);
            }
            return -1;
        }
    };
public:
    int power(unsigned idx,int mode=-1){
        Socket s;if(s.fd<0||!idx)return -1;
        timeval timeout{0,50000};
        if(setsockopt(s.fd,SOL_SOCKET,SO_RCVTIMEO,&timeout,sizeof timeout))return -1;
        Message family(GENL_ID_CTRL,CTRL_CMD_GETFAMILY,1);
        family.add(CTRL_ATTR_FAMILY_NAME,"nl80211",8);
        int id=family.request(s.fd,CTRL_ATTR_FAMILY_ID);if(id<0)return -1;
        Message msg(id,mode<0?NL80211_CMD_GET_POWER_SAVE:NL80211_CMD_SET_POWER_SAVE,2,mode>=0);
        msg.add(NL80211_ATTR_IFINDEX,&idx,4);
        if(mode>=0)msg.add(NL80211_ATTR_PS_STATE,&mode,4);
        return msg.request(s.fd,mode<0?NL80211_ATTR_PS_STATE:0);
    }
}; 
}
