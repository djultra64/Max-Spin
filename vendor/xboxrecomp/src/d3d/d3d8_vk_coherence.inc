/* Shared by the Vulkan backend and its deterministic readback failure test. */
static int coherence_shape(const RjpQuery*q,uint32_t bytes){
 if(q&&q->format==18u){
  RjpMip m;unsigned type=(q->header[0]>>16)&7u;
  if(q->level||!q->resource||((q->header[3]>>8)&255u)!=18u)return 0;
  if(type==4u){if(q->parent||!rjp_mip_at(q->header,0,&m))return 0;}
  else if(type==5u){
   if(q->parent){if(!rjp_mip_surface(q->parent,q->parent_header,q->header,&m))return 0;}
   else{uint32_t p[5];memcpy(p,q->header,sizeof p);p[0]=(p[0]&~0x70000u)|0x40000u;if(!rjp_mip_at(p,0,&m))return 0;}
  }else return 0;
  return q->resolved_data==m.bits&&q->width==m.width&&q->height==m.height&&q->pitch==m.pitch&&bytes==m.bytes;
 }
 if(!q||(((q->header[0]>>16)&7u)!=4u&&((q->header[0]>>16)&7u)!=5u)||q->format!=6||!q->resource||!q->header[1]||((q->header[3]>>8)&255u)!=6u||!q->width||!q->height||q->width>512||q->height>512||
 (q->width&(q->width-1))||(q->height&(q->height-1))||q->pitch!=q->width*4u||bytes!=(uint64_t)q->pitch*q->height)return 0;
 if(((q->header[0]>>16)&7u)==4u){
  /* Parent identity remains authentic and unchanged. A nonzero mip Data is
   * an exact original-factory view, not a forged parent texture header. */
  RjpMip mip;if(q->parent||!rjp_mip_at(q->header,q->level,&mip))return 0;
  return q->resolved_data==mip.bits&&q->width==mip.width&&q->height==mip.height&&q->pitch==mip.pitch;
 }
 /* Legacy direct Surface reads retain their original level0 shape contract.
  * The Save exporter uses its still-live parent for all new mip readbacks. */
 if(q->level)return 0;
 return q->resolved_data==q->header[1]||(q->header[1]<0x04000000u&&q->resolved_data==0x80000000u+q->header[1]);
}
static int cd_enabled;
static _Thread_local D3D8VkCoherenceDiagnostic*cd_scope;
void d3d8_vk_coherence_diagnostic_scope(D3D8VkCoherenceDiagnostic*d){cd_scope=cd_enabled?d:NULL;}
void d3d8_vk_coherence_diagnostic_reject(uint32_t stage,const RjpQuery*q){
 if(cd_scope&&!cd_scope->stage){cd_scope->version=1;cd_scope->stage=stage;if(q)cd_scope->query=*q;}
}
void d3d8_vk_coherence_diagnostic_result(int result){if(cd_scope){cd_scope->backend_result=result;cd_scope->observed|=16;}}
static int cd_test(int ok,uint32_t stage,const RjpQuery*q){
 if(!ok){d3d8_vk_coherence_diagnostic_reject(stage,q);}return ok;
}
#define CD_REQUIRE(expr,stage,ret,q) do{if(!cd_test(!!(expr),stage,q))return ret;}while(0)
int d3d8_vk_coherence_read(const RjpQuery*input,void*out,uint32_t bytes,D3D8VkCoherenceProof*proof){
 CD_REQUIRE(input&&out&&proof,MCD_READ_ARGS,0,input);
 CD_REQUIRE(sn_accessible(),MCD_READ_OWNER,0,input);
 CD_REQUIRE(rjp_enabled(),MCD_READ_TRACKING,0,input);
 CD_REQUIRE(vk.ready,MCD_READ_DEVICE,0,input);
 RjpQuery q=*input;
 CD_REQUIRE(coherence_shape(&q,bytes),MCD_READ_SHAPE,0,&q);
 XboxNv2aDrainState before,after;uint32_t base,size;uint64_t epoch;
 CD_REQUIRE(xbox_Nv2aDrainSnapshot(&before),MCD_DRAIN_BEFORE,0,&q);
 if(cd_scope){cd_scope->get=before.get;cd_scope->put=before.put;cd_scope->observed|=2;}
 CD_REQUIRE(xbox_ContiguousEpoch(q.resolved_data,bytes,&base,&size,&epoch),MCD_EPOCH_BEFORE,0,&q);
 if(cd_scope){cd_scope->base=base;cd_scope->size=size;cd_scope->epoch=epoch;cd_scope->observed|=4;}
 RtColor*c=rt_find(q.resolved_data);
 CD_REQUIRE(c,MCD_RT_MISSING,0,&q);
 CD_REQUIRE(!c->depth_only,MCD_RT_DEPTH,0,&q);
 CD_REQUIRE(c->desc.width==q.width,MCD_RT_WIDTH,0,&q);
 CD_REQUIRE(c->desc.height==q.height,MCD_RT_HEIGHT,0,&q);
 CD_REQUIRE(c->desc.color_pitch==q.pitch,MCD_RT_PITCH,0,&q);
 CD_REQUIRE(!(c->desc.format&0xf000u),MCD_RT_FORMAT_HIGH,0,&q);
 CD_REQUIRE((c->desc.format&255u)==0x28u,MCD_RT_FORMAT_LOW,0,&q);
 CD_REQUIRE(frame_submit(),MCD_READ_DEVICE,0,&q);
 VksSource*image=vkr_image(&sn_versions,c->tex.img);
 CD_REQUIRE(image,MCD_REGISTRY_MISSING,0,&q);
 CD_REQUIRE(image->content_version,MCD_REGISTRY_CONTENT,0,&q);
 q.allocation=image->storage_identity;q.contents=image->content_version;q.guest_epoch=epoch;
 RjpProof source;int attested=rjp_query(&q,&source);
 if(!attested&&cd_scope)rjp_query_diagnostic(&q,&cd_scope->rjp);
 CD_REQUIRE(attested,MCD_RJP_QUERY,0,&q);
 if(cd_scope){cd_scope->source=source;cd_scope->observed|=8;}
 /* GPU images contain active pixels only. Owned row padding is deterministic;
  * the typed frontend must copy active rows and preserve original guest padding. */
 unsigned char*staging=calloc(1,bytes);CD_REQUIRE(staging,MCD_STAGING,0,&q);
 /* Only a completed GPU copy can certify the pixels. A failed submission
  * returns -1 and must leave the caller's buffer and proof untouched. */
 int ok=d3d8_vk_rt_readback(q.resolved_data,staging,q.pitch)==1;
 if(!ok)d3d8_vk_coherence_diagnostic_reject(MCD_READBACK,&q);
 uint64_t after_epoch=0;uint32_t after_base=0,after_size=0;
 image=vkr_image(&sn_versions,c->tex.img);RjpProof validated;
 ok=ok&&cd_test(rt_find(q.resolved_data)==c,MCD_POST_RT,&q)&&
 cd_test(image!=NULL,MCD_POST_REGISTRY,&q)&&cd_test(image->storage_identity==q.allocation,MCD_POST_ALLOCATION,&q)&&
 cd_test(image->content_version==q.contents,MCD_POST_CONTENT,&q)&&
 cd_test(xbox_ContiguousEpoch(q.resolved_data,bytes,&after_base,&after_size,&after_epoch),MCD_POST_EPOCH_LOOKUP,&q)&&
 cd_test(after_epoch==epoch,MCD_POST_EPOCH,&q)&&cd_test(after_base==base,MCD_POST_BASE,&q)&&cd_test(after_size==size,MCD_POST_SIZE,&q)&&
 cd_test(xbox_Nv2aDrainSnapshot(&after),MCD_POST_DRAIN,&q)&&cd_test(after.get==before.get,MCD_POST_GET,&q)&&
 cd_test(after.put==before.put,MCD_POST_PUT,&q)&&cd_test(rjp_query(&q,&validated),MCD_POST_RJP,&q)&&
 cd_test(validated.guest_id==source.guest_id,MCD_POST_GUEST,&q)&&cd_test(validated.producer_serial==source.producer_serial,MCD_POST_SERIAL,&q);
 /* after scalars were initialized above; do not inspect uninitialized after
  * drain or validated proof when the original short circuit skipped them. */
 if(cd_scope){cd_scope->after_epoch=after_epoch;cd_scope->after_base=after_base;cd_scope->after_size=after_size;}
 if(ok){D3D8VkCoherenceProof result={source,after.get,after.put,q.width,q.height,q.pitch};memcpy(out,staging,bytes);*proof=result;}
 free(staging);return ok;
}

int d3d8_vk_coherence_source(const RjpQuery*q,void*out,uint32_t bytes,D3D8VkCoherenceProof*proof){
 CD_REQUIRE(q&&out&&proof,MCD_SOURCE_ARGS,-1,q);
 CD_REQUIRE(sn_accessible(),MCD_SOURCE_OWNER,-1,q);
 CD_REQUIRE(rjp_enabled(),MCD_SOURCE_TRACKING,-1,q);
 CD_REQUIRE(vk.ready,MCD_SOURCE_DEVICE,-1,q);
 CD_REQUIRE(coherence_shape(q,bytes),MCD_SOURCE_SHAPE,-1,q);
 uint32_t base,size;uint64_t epoch=0;
 if(q->resolved_data>=0x80000000u)CD_REQUIRE(xbox_ContiguousEpoch(q->resolved_data,bytes,&base,&size,&epoch),MCD_SOURCE_EPOCH,-1,q);
 int classification=rjp_cpu_classify(q->resolved_data,bytes,epoch);
 if(cd_scope){cd_scope->classify=classification;cd_scope->bytes=bytes;cd_scope->observed|=1;}
 if(classification==0)return 0;
 return d3d8_vk_coherence_read(q,out,bytes,proof)?1:-1;
}
#undef CD_REQUIRE

int d3d8_vk_rt_holds(uint32_t address){
 const RtColor*c=vk.ready?rt_find(address):NULL;
 return c&&c->life.written&&!rt_color_reused(c);
}
