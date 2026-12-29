#pragma once
#include <stdio.h>
#include <string.h>
#include <limits.h>

// Reuse the level handle and stdio read-ahead across the spooler's 2/8 KiB
// requests. No whole-level allocation: memory use stays at 64 KiB on Old 3DS.
class R2SectorReader
{
    FILE* file;
    char path[1024], buffer[65536];
    long size, position;
public:
    R2SectorReader() : file(NULL), size(0), position(0) { path[0]=0; }
    ~R2SectorReader() { Close(); }
    void Close()
    {
        if (file) fclose(file);
        file=NULL; path[0]=0; size=position=0;
    }
    int Read(const char* name, void* destination, int sector, int sectors)
    {
        if (!name || !destination || sector<0 || sectors<0 || sector>LONG_MAX/2048)
            return -1;
        if (!file || strcmp(path,name))
        {
            Close();
            if (strlen(name)>=sizeof(path)) return -1;
            file=fopen(name,"rb");
            if (!file) return -1;
            setvbuf(file,buffer,_IOFBF,sizeof(buffer));
            if (fseek(file,0,SEEK_END) || (size=ftell(file))<0 || fseek(file,0,SEEK_SET))
            { Close(); return -1; }
            strcpy(path,name);
        }
        const long offset=(long)sector*2048;
        if (offset>size) return 0;
        const long available=(size-offset)/2048;
        if (sectors>available) sectors=(int)available;
        // Avoid fseek on contiguous chunks: it discards useful read-ahead.
        if (position!=offset && fseek(file,offset,SEEK_SET)) return -1;
        const size_t bytes=fread(destination,1,(size_t)sectors*2048,file);
        position=offset+(long)bytes;
        return (int)(bytes/2048);
    }
};
