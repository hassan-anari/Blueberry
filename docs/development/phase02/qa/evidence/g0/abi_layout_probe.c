#include <stdio.h>
#include <stddef.h>
#include "bbf_module.h"
#define P(t,f) printf("%s.%s %zu\n",#t,#f,offsetof(t,f));
int main(void){
printf("sizeof desc %zu host %zu res %zu prog %zu\n",sizeof(bbf_module_desc),sizeof(bbf_host_api),sizeof(bbf_mod_resources),sizeof(bbf_progress));
P(bbf_module_desc,id)P(bbf_module_desc,version)P(bbf_module_desc,core_api_min)P(bbf_module_desc,provides)P(bbf_module_desc,requires_caps)P(bbf_module_desc,create)P(bbf_module_desc,destroy)P(bbf_module_desc,query)P(bbf_module_desc,active_work)P(bbf_module_desc,cancel_all)P(bbf_module_desc,resources)
P(bbf_host_api,core_api)P(bbf_host_api,log)P(bbf_host_api,require)P(bbf_host_api,path)P(bbf_host_api,locale)P(bbf_host_api,network_available)
P(bbf_mod_resources,worker_threads)P(bbf_mod_resources,bytes_reserved)P(bbf_mod_resources,rendering)
P(bbf_progress,report)P(bbf_progress,cancel)
return 0;}
