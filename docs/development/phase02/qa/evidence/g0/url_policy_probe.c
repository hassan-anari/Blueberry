#include <stdio.h>
#include "bbf_platform.h"
int main(void){const char*u[]={"http://127.0.0.1:8080/c.json","http://localhost/x","http://127.0.0.1.evil.com/","http://localhost@evil.com/","http://evil.com/","HTTP://evil.com/","https://api.github.com/","ftp://x/","http://[::1]:9/","http://[::1]evil.com/","\\\\attacker\\share\\pkg.zip","//attacker/share/pkg.zip","C:\\pkgs\\a.zip",0};
for(int i=0;u[i];i++){bbf_error e; printf("%-32s -> %s\n",u[i],bbf_status_name(bbf_net_url_policy(u[i],&e)));}return 0;}
