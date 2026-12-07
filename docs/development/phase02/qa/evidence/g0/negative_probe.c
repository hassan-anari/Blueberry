/* E-QA independent G0 negative probe (not committed as test source; evidence only) */
#include <stdio.h>
#include <string.h>
#include "bbf_core.h"
#include "bbf_module.h"
#include "bbf_crypto.h"
#include "bbf_pkg.h"
#include "bbf_storage.h"
#include "bbf_settings.h"
#include "bbf_ui.h"
#include "bbf_jobs.h"
#include "bbf_host.h"
#include "bbf_caps.h"
static int fails=0,n=0;
#define CHECK(c,msg) do{n++; if(c) printf("PASS %s\n",msg); else {fails++; printf("FAIL %s\n",msg);} }while(0)
static int c_(const bbf_host_api*h,const char*p,bbf_module_inst**o,char*e,size_t l){(void)h;(void)p;(void)o;(void)e;(void)l;return 0;}
static void d_(bbf_module_inst*m){(void)m;}
static const void*q_(bbf_module_inst*m,const char*c){(void)m;(void)c;return 0;}
static int a_(bbf_module_inst*m){(void)m;return 0;}
static void x_(bbf_module_inst*m){(void)m;}
static void r_(bbf_module_inst*m,bbf_mod_resources*o){(void)m;(void)o;}
int main(void){
  bbf_error e; bbf_module_desc d; memset(&d,0,sizeof d);
  d.abi=BBF_MODULE_ABI; d.size=sizeof d; d.id="qa"; d.version="1.0.0"; d.core_api_min=1; d.core_api_max=1;
  d.create=c_; d.destroy=d_; d.query=q_; d.active_work=a_; d.cancel_all=x_; d.resources=r_;
  CHECK(bbf_module_negotiate(&d,BBF_MODULE_ABI,BBF_CORE_API_VERSION,&e)==BBF_OK,"negotiate valid desc OK");
  CHECK(bbf_module_negotiate(NULL,1,1,&e)==BBF_E_INCOMPATIBLE,"NULL desc -> INCOMPATIBLE");
  CHECK(bbf_module_negotiate(&d,2,1,&e)==BBF_E_INCOMPATIBLE,"host ABI 2 vs module 1 rejected");
  CHECK(bbf_module_negotiate(&d,1,2,&e)==BBF_E_INCOMPATIBLE,"core API outside range rejected");
  {bbf_module_desc s=d; s.size=8; CHECK(bbf_module_negotiate(&s,1,1,&e)==BBF_E_INCOMPATIBLE,"truncated descriptor rejected");}
  {bbf_module_desc s=d; s.cancel_all=0; CHECK(bbf_module_negotiate(&s,1,1,&e)==BBF_E_FORMAT,"missing entry point rejected");}
  {bbf_module_desc s=d; s.version="1.x"; CHECK(bbf_module_negotiate(&s,1,1,&e)==BBF_E_FORMAT,"invalid SemVer rejected");}
  {bbf_module_desc s=d; s.core_api_min=2; s.core_api_max=1; CHECK(bbf_module_negotiate(&s,1,1,&e)==BBF_E_INCOMPATIBLE,"inverted core range rejected");}
  CHECK(bbf_cap_table_check(NULL,1,8,&e)==BBF_E_UNAVAILABLE,"NULL cap table -> UNAVAILABLE");
  {bbf_struct_header h={1,4}; CHECK(bbf_cap_table_check(&h,1,16,&e)==BBF_E_INCOMPATIBLE,"short cap table rejected");}
  {bbf_struct_header h={2,64}; CHECK(bbf_cap_table_check(&h,1,16,&e)==BBF_E_INCOMPATIBLE,"cap table wrong abi rejected");}
  CHECK(bbf_cap_list_contains("media.probe@1,media.audio@1","media.audio@1")==1,"cap list contains exact");
  CHECK(bbf_cap_list_contains("media.audio@10","media.audio@1")==0,"cap list no prefix false-positive");
  { char hx[65]; bbf_sha256_hex("abc",3,hx); CHECK(strcmp(hx,"ba7816bf8f01cfea414140de5dae2223b00361a396177a9cb410ff61f20015ad")==0,"SHA-256('abc') NIST vector");}
  { char hx[65]; bbf_sha256_hex("",0,hx); CHECK(strcmp(hx,"e3b0c44298fc1c149afbf4c8996fb92427ae41e4649b934ca495991b7852b855")==0,"SHA-256('') vector");}
  CHECK(bbf_ed25519_verify("00","x",1,"00")!=BBF_OK,"Ed25519 stub never valid");
  CHECK(bbf_random_bytes((char[4]){0},4)!=BBF_OK,"RNG stub not OK");
  { char u[37]; CHECK(bbf_uuid_v4(u)!=BBF_OK,"uuid_v4 stub not OK (no fake randomness)");}
  CHECK(bbf_uuid_is_canonical("123e4567-e89b-42d3-a456-426614174000")==1,"canonical uuid accepted");
  CHECK(bbf_uuid_is_canonical("123E4567-E89B-42D3-A456-426614174000")==0,"uppercase uuid rejected");
  CHECK(bbf_pkg_class_of("totally-new-kind")==BBF_PKG_UNKNOWN,"unknown package kind -> UNKNOWN (fail-closed)");
  CHECK(bbf_pkg_class_of(NULL)==BBF_PKG_UNKNOWN,"NULL kind -> UNKNOWN");
  CHECK(bbf_path_component_safe("../evil")==0,"path ../ rejected");
  CHECK(bbf_path_component_safe("C:/x")==0,"drive path rejected");
  CHECK(bbf_path_component_safe("/abs")==0,"absolute path rejected");
  CHECK(bbf_pkg_open(NULL,&e)==NULL,"pkg_open stub returns NULL");
  CHECK(bbf_pkg_trust_count(NULL)<=0,"trust count NULL -> no keys");
  CHECK(bbf_pkg_verify(NULL,"x",&e)!=BBF_OK,"pkg_verify NULL not OK");
  CHECK(bbf_pkg_install(NULL,"x","*",NULL,&e)!=BBF_OK,"pkg_install NULL not OK");
  { bbf_extract_limits l; memset(&l,0,sizeof l); CHECK(bbf_extract_zip_safe("x.zip","out",&l,0,&e)!=BBF_OK,"extract stub not OK");}
  CHECK(bbf_store_open(NULL,"x",&e)==NULL,"store_open stub NULL");
  CHECK(bbf_tx_begin(NULL,&e)!=BBF_OK,"tx_begin NULL not OK");
  CHECK(bbf_settings_open("/tmp",&e)==NULL,"settings_open stub NULL");
  CHECK(bbf_ui_new(NULL,&e)==NULL,"ui_new stub NULL");
  CHECK(bbf_ui_route_count(NULL)<=0,"route count NULL <=0");
  CHECK(bbf_jobs_new(NULL,&e)==NULL,"jobs_new stub NULL");
  CHECK(bbf_job_result(NULL)==BBF_E_ARG,"job_result(NULL) -> E_ARG");
  bbf_job_cancel(NULL); bbf_job_release(NULL); CHECK(1,"job cancel/release NULL safe");
  CHECK(bbf_job_wait(NULL,10)==0,"job_wait NULL -> 0 (not done, per contract boolean)");
  CHECK(bbf_host_new(NULL,&e)==NULL,"host_new stub NULL");
  CHECK(bbf_host_unload(NULL,"x",10,&e)!=BBF_OK,"host_unload NULL not OK");
  CHECK(bbf_caps_count(NULL)<=0,"caps_count NULL <=0");
  CHECK(bbf_version_cmp("1.2.0","1.10.0")<0,"semver numeric compare");
  CHECK(bbf_version_cmp("1.0.0-alpha","1.0.0")<0,"prerelease < release");
  CHECK(bbf_version_satisfies("1.4.2","^1.2")==1 && bbf_version_satisfies("2.0.0","^1.2")==0,"caret constraint");
  CHECK(strcmp(bbf_status_name(-23),"BBF_E_NOT_IMPLEMENTED")==0 && strcmp(bbf_status_name(-55),"BBF_STATUS_UNKNOWN")==0,"status names");
  CHECK(strcmp(bbf_build()->channel,"engineering")==0,"build channel engineering");
  printf("SUMMARY %d checks, %d fail\n",n,fails); return fails!=0;
}
