#include <stdio.h>
#include <stdlib.h>
int main(int argc,char**argv){long n=argc*4000000L,c=0,cap=0,*xs=0;for(long i=0;i<n;i++){if(c==cap){cap=cap?cap*2:8;xs=realloc(xs,cap*8);}xs[c++]=i%100;}
long t=0;for(int r=0;r<50;r++)for(long k=0;k<c;k++)t+=xs[k];printf("%ld\n",t);}
