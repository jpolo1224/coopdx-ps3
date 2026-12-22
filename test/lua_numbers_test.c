#include <stdio.h>
#include <string.h>
#include <limits.h>
#include "lua_numbers.h"
int main(){char a[64],b[64];unsigned long long s=88172645463325252ULL;long long ed[]={0,1,-1,9,10,-10,4294967295LL,4294967296LL,-4294967296LL,42949672960LL,LLONG_MAX,LLONG_MIN,LLONG_MIN+1};
for(long i=0;i<20000000;i++){long long v;if(i<13)v=ed[i];else{s^=s<<13;s^=s>>7;s^=s<<17;v=(long long)s>>(s&63);}
if(i%8&&i>13){size_t n=ps3_integer2str(a,v);if(n!=strlen(a))return puts("FAIL len");long long w=0;const char*p=a;int neg=*p=='-';p+=neg;while(*p)w=w*10-(*p++-'0');if(!neg)w=-w;if(w!=v)return printf("FAIL %lld %s\n",v,a);continue;}
snprintf(b,64,"%lld",v);if(ps3_integer2str(a,v)!=strlen(b)||strcmp(a,b))return printf("FAIL %s %s\n",a,b);}puts("numbers PASS");}
