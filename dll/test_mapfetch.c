#include "core.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
void plat_set_log(const char *p);
int main(int argc,char**argv){
    bb_cfg c; memset(&c,0,sizeof c); c.is_host=1; c.port=(u16)atoi(argv[1]); c.nseats=3; c.mode=MODE_COOP; c.delay=4;
    FILE*f=fopen(argv[2],"rb"); fseek(f,0,2); c.maplen=ftell(f); fseek(f,0,0); c.map=malloc(c.maplen); fread(c.map,1,c.maplen,f); fclose(f);
    c.mapcrc=bb_crc32(c.map,c.maplen); memcpy(c.mapname,c.map+8,63);
    plat_set_log("/tmp/bbt_mapfetch.log"); core_start(&c);
    printf("crc hote %08x\n",c.mapcrc); fflush(stdout); sleep(4); return 0; }
