#include <stdio.h>
#include <string.h>
#include <stdint.h>
#include "migrations/m0001_identity.h"
#include "migrations/m0002_operations.h"
#include "migrations/m0003_pin_verify.h"
#include "migrations/m0004_pin_installed.h"
#include "migrations/m0005_sync.h"
#include "migrations/m0006_corrections.h"
#include "migrations/m0007_obsolete_failed.h"
#ifdef HAS8
#include "migrations/m0008_unknown_exit.h"
#endif
static void dump(int v,const char*const*p,const char*dir){char fn[64];snprintf(fn,64,"%s/step%d.bin",dir,v);FILE*f=fopen(fn,"wb");for(int i=0;p[i];i++)fwrite(p[i],1,strlen(p[i]),f);fclose(f);}
int main(int c,char**a){dump(1,M0001_UP,a[1]);dump(2,M0002_UP,a[1]);dump(3,M0003_UP,a[1]);dump(4,M0004_UP,a[1]);dump(5,M0005_UP,a[1]);dump(6,M0006_UP,a[1]);dump(7,M0007_UP,a[1]);
#ifdef HAS8
dump(8,M0008_UP,a[1]);
#endif
return 0;}
