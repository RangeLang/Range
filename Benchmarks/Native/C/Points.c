#include <stdio.h>
typedef struct{long x,y;}P;
P plus(P a,P b){return (P){a.x+b.x,a.y+b.y};} long dot(P a,P b){return a.x*b.x+a.y*b.y;}
int main(int argc,char**argv){long n=argc*50000000L,t=0;P p={0,0};for(long i=0;i<n;i++){p=plus(p,(P){1,i%3});t+=dot(p,(P){1,1})%5;}printf("%ld\n",t);}
