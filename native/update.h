#pragma once
#include <string.h>

// Is there a newer Phase EQ? Only asked when someone clicks "Check for updates".
namespace phase {
struct Version {
    unsigned part[3]={};
    bool above(const Version& other) const {
        for(int i=0;i<3;++i)if(part[i]!=other.part[i])return part[i]>other.part[i];
        return false;
    }
};
// The highest release in GitHub's feed. The feed lists betas too, which "latest release" leaves out.
// Release notes arrive in it with their < escaped, so nothing written there can look like a version.
inline bool newestIn(const char* feed,Version& newest) {
    static const char mark[]="<id>tag:github.com,2008:Repository/";
    bool found=false;
    for(const char* at=feed;(at=strstr(at,mark))!=nullptr;) {
        at+=sizeof mark-1;
        while(*at>='0' && *at<='9')++at;
        if(*at!='/')continue;
        if(*++at=='v')++at;
        Version v;
        bool good=true;
        for(int i=0;i<3 && good;++i) {
            unsigned digits=0;
            for(;*at>='0' && *at<='9' && digits<6;++at,++digits)v.part[i]=v.part[i]*10+unsigned(*at-'0');
            good=digits && (i==2 || *at=='.');
            if(good && i<2)++at;
        }
        if(!good || strncmp(at,"</id>",5))continue;
        if(!found || v.above(newest))newest=v;
        found=true;
    }
    return found;
}
}
