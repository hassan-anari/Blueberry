#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "bbf/bbf_core.h"
int main(void){ const char al[]="0123456789.-+^~=<>|* abvx\t"; char r[300], v[80]; unsigned seed=12345; long n=0, acc=0;
 for (int it=0; it<400000; it++){ int L=rand_r(&seed)%((it%7==0)?290:40); for(int i=0;i<L;i++) r[i]=al[rand_r(&seed)%(sizeof al-1)]; r[L]=0;
  int M=rand_r(&seed)%30; for(int i=0;i<M;i++) v[i]=al[rand_r(&seed)%17]; v[M]=0;
  int rv=bbf_version_range_valid(r), s1=bbf_version_satisfies("1.2.3",r), s2=bbf_version_satisfies(v,r);
  if(!rv && (s1||s2)){printf("INVALID RANGE MATCHED: [%s] v=[%s]\n",r,v); return 1;}
  if (s2 && !bbf_version_valid(v)) {printf("NONCANONICAL VERSION MATCHED [%s] [%s]\n",v,r); return 1;}
  acc+=rv; n++; bbf_version_cmp(v,r); bbf_version_identical(v,r); bbf_version_package_valid(v);}
 printf("fuzz ok n=%ld valid_ranges=%ld\n",n,acc); return 0;}
