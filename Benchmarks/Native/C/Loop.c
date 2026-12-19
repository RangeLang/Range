#include <stdio.h>
int main(int argc,char**argv){long n=argc*200000000L,t=0;for(long i=0;i<n;i++)t+=i%7*3;printf("%ld\n",t);}
