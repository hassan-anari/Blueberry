#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdint.h>
#include "../rev5/src/platform/bbf_platform_internal.h"
static int cl(const char*a,int rel){uint16_t w[400];size_t n=strlen(a),o;for(size_t i=0;i<n;i++)w[i]=(unsigned char)a[i];return bbf__nt_target_classify(w,n,rel,&o);}
int main(void){const char*c[]={"\\??\\C:\\x","\\??\\c:","\\\\?\\Z:\\","\\??\\UNC\\s\\x","\\??\\unc\\s","\\??\\Global\\UNC\\s","\\??\\GLOBALROOT\\Device\\Mup","\\??\\pipe\\x","\\Device\\Mup\\s","\\GLOBAL??\\UNC\\s","\\\\.\\C:\\x","\\\\server\\s","C:\\x","\\??\\C:x","\\??\\C:/x","\\??\\Volume{12345678-1234-1234-1234-123456789abc}\\x","\\??\\volume{12345678-1234-1234-1234-123456789ABC}","\\??\\Volume{12345678-1234-1234-1234-123456789abcd}\\","\\??\\Volume{1234}\\","\\?\\?\\C:\\","\\??\\","\\??\\C",NULL};
for(int i=0;c[i];i++)printf("%-60s abs=%d\n",c[i],cl(c[i],0));
const char*r[]={"..\\x","x\\y","\\x","/x","C:x","x:s","a\\..\\..\\b",NULL};for(int i=0;r[i];i++)printf("%-60s rel=%d\n",r[i],cl(r[i],1));
unsigned seed=7; long ok=0; for(int it=0;it<2000000;it++){uint16_t w[64]; size_t n=rand_r(&seed)%64; const char al[]="\\?:.{}-/VvOoLlUuMmEeCcNn0123456789abcdefGgBb"; for(size_t i=0;i<n;i++) w[i]=(uint16_t)al[rand_r(&seed)%(sizeof al-1)]; size_t o; int k=bbf__nt_target_classify(w,n,rand_r(&seed)&1,&o); if(k==1||k==2){ ok++; if(!(w[0]=='\\'&&w[2]=='?'&&w[3]=='\\')){puts("BAD");return 1;} if(k==1 && !(((w[4]|32)>='a'&&(w[4]|32)<='z')&&w[5]==':')){puts("BAD drive");return 1;} }}
printf("fuzz ok accepted_abs=%ld\n",ok);}
