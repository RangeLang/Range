#include <stdio.h>
#include <stdlib.h>
#include <string.h>
int main(int argc,char**argv){const char*s="let x: 42 + y // a comment\n";size_t len=strlen(s);char*t=malloc(len<<12);for(int i=0;i<4096;i++)memcpy(t+i*len,s,len);len<<=12;
long l=0;for(int r=0;r<argc*1500;r++)for(size_t k=0;k<len;k++){unsigned char b=t[k];if(b>=97&&b<=122)l++;}printf("%ld\n",l);}
