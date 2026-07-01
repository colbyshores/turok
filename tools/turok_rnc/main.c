#include <stdio.h>
#include <stdlib.h>
#include <stdint.h>
#include "rnc_pp.h"
extern WORD UnpackRNC(RNC_fileptr, BYTE *);

int main(int argc, char **argv){
    if(argc!=4){ fprintf(stderr,"usage: %s <rom> <hexoffset> <out.bin>\n",argv[0]); return 2; }
    FILE *f=fopen(argv[1],"rb"); if(!f){perror("rom");return 1;}
    fseek(f,0,SEEK_END); long romsz=ftell(f); fseek(f,0,SEEK_SET);
    unsigned char *rom=malloc(romsz);
    if(fread(rom,1,romsz,f)!=(size_t)romsz){perror("read");return 1;} fclose(f);
    unsigned long off=strtoul(argv[2],0,0);
    RNC_fileptr h=(RNC_fileptr)(rom+off);
    if(h->Id[0]!='R'||h->Id[1]!='N'||h->Id[2]!='C'){fprintf(stderr,"no RNC sig at 0x%lx\n",off);return 1;}
    unsigned int usz=BIGENDIANL(h->UncompressedSize);
    unsigned int csz=BIGENDIANL(h->CompressedSize);
    fprintf(stderr,"RNC method=%d packed=%u unpacked=%u\n",h->Method,csz,usz);
    unsigned char *out=calloc(usz+16,1);
    WORD r=UnpackRNC(h,out);
    if(r!=RNCERROR_OK){fprintf(stderr,"UnpackRNC error %d\n",(short)r);return 1;}
    FILE *o=fopen(argv[3],"wb"); fwrite(out,1,usz,o); fclose(o);
    fprintf(stderr,"wrote %u bytes to %s\n",usz,argv[3]);
    return 0;
}
