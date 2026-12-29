#include "../sector_reader.h"
#include <assert.h>
#include <vector>
#include <stdio.h>

int main()
{
    const char* names[]={"work/sector-test-a.bin","work/sector-test-b.bin"};
    std::vector<unsigned char> data(200*2048), read(16*2048);
    for (unsigned i=0;i<data.size();i++) data[i]=(i*37+i/2048)%251;
    for (int i=0;i<2;i++)
    {
        FILE* f=fopen(names[i],"wb"); assert(f);
        assert(fwrite(data.data(),1,data.size()-i*2048,f)==data.size()-i*2048);
        fclose(f);
    }
    R2SectorReader reader;
    for (int i=0;i<160;i++)
    {
        int sector=(i%2) ? i : (i*37)%175;
        assert(reader.Read(names[0],read.data(),sector,16)==16);
        assert(!memcmp(read.data(),data.data()+sector*2048,read.size()));
    }
    assert(reader.Read(names[0],read.data(),197,16)==3);
    assert(reader.Read(names[0],read.data(),201,16)==0);
    assert(reader.Read(names[1],read.data(),198,16)==1);
    assert(reader.Read(names[0],read.data(),-1,16)==-1);
    assert(reader.Read(names[0],read.data(),1,-1)==-1);
    reader.Close();
    assert(reader.Read(names[0],read.data(),0,1)==1);
    reader.Close();
    for (int i=0;i<2;i++) remove(names[i]);
    puts("PASS: buffered sector reads, random/sequential seeks, EOF, city changes and reset");
}
