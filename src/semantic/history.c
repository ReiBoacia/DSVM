#include "private.h"
/* A previous result is a local observation, never an installation record.
   No persisted pathname, text or model output enters this reuse cache. */
static bool standalone(const SemFile *old)
{
    if(!sem_known(old->facts[SL_FORMAT])||!old->format||old->format!=old->hint||
       old->member||old->peer||old->dependency||sem_bad(old)||
       (old->evidence&(SE_LIMIT|SE_REVIEW|SE_OPAQUE|SE_INDEX|SE_WHEEL|SE_SOURCE)))return false;
    switch(old->format){
    case SF_PNG:case SF_JPEG:case SF_GIF:case SF_BMP:case SF_DDS:case SF_WEBP:case SF_ICO:
    case SF_TIFF:case SF_TGA:case SF_FLAC:case SF_OGG:case SF_WAVE:case SF_AVI:case SF_BINK:
    case SF_MP4:case SF_ADTS:case SF_MP3:case SF_MATROSKA:case SF_WEBM:case SF_MIDI:case SF_AIFF:
    case SF_PDF:case SF_WORD:case SF_EXCEL:case SF_SLIDES:case SF_DOC:case SF_PPT:case SF_XLS:
    case SF_EPUB:case SF_ODT:case SF_ODS:case SF_ODP:case SF_FLV:case SF_AVIF:case SF_HEIF:
    case SF_7Z:case SF_GZIP:case SF_RAR:case SF_XZ:case SF_ZIP:case SF_ZSTD:case SF_BZIP2:
    case SF_OPENTYPE:case SF_WOFF:case SF_WOFF2:case SF_FONTSET:case SF_EOT:
    case SF_VMDK:case SF_VDI:case SF_VHD:case SF_VHDX:case SF_QCOW:
    case SF_BLEND:case SF_AR:case SF_RTF:case SF_PSD:case SF_SQLITE:return true;
    default:return false;
    }
}
static size_t key(const DsvmFile *f,size_t mask)
{
    uint64_t x=le64(f->file_id)^le64(f->file_id+8)^f->volume_serial;
    x^=x>>33;x*=UINT64_C(0xff51afd7ed558ccd);x^=x>>33;
    return (size_t)x&mask;
}
void sem_history_apply(SRun *s)
{
    const SemHistory *h=s->opt.history;
    if(!h||s->opt.metadata_only||s->opt.no_cache||!h->inventory||!h->result)return;
    const DsvmAnalysis *a=h->inventory;const DsvmSemantic *o=h->result;
    if(!o->dkb||o->error||o->cancelled||!o->rows||a->count!=o->count||!a->entries||a->count>=UINT32_MAX)return;
    size_t cap=128;while(cap<o->count*2&&cap<(1u<<23))cap*=2;
    uint32_t *idx=calloc(cap,sizeof(*idx));if(!idx)return;
    for(uint32_t j=0;j<o->count;j++){
        if(!(j%4096)&&!sem_tick(s,SEM_MANIFESTS,j,o->count+1))goto end;
        if(s->review&&!s->review[j])continue;
        const SemFile *r=o->rows+j;
        if(!standalone(r))continue;
        size_t pos=key(&a->entries[j].file,cap-1);
        for(unsigned n=0;n<32;n++,pos=(pos+1)&(cap-1)){
            if(!idx[pos]){idx[pos]=j+1;break;}
        }
    }
    for(uint32_t i=0;i<s->out->count;i++){
        if(!(i%2048)&&!sem_tick(s,SEM_MANIFESTS,i,s->out->count+1))break;
        if(s->review&&!s->review[i])continue;
        const DsvmFile *f=sf(s,i);SemFile *r=s->out->rows+i;
        if(!r->hint||sem_bad(r)||f->links!=1||sem_skip_row(s,i)||!f->identity_known||!f->change_known)continue;
        size_t pos=key(f,cap-1);
        for(unsigned n=0;n<32&&idx[pos];n++,pos=(pos+1)&(cap-1)){
            uint32_t j=idx[pos]-1;const DsvmFile *old=&a->entries[j].file;
            const SemFile *prior=o->rows+j;
            if(!ds_same_id(old,f))continue;
            if(!ds_same_state(old,f)||wcscmp(old->path,f->path)||prior->hint!=r->hint||
               (o->mode<s->opt.mode&&((r->hint==SF_MP4||r->hint==SF_WEBM||r->hint==SF_OGG||
               r->hint==SF_MATROSKA||r->hint==SF_AVI)&&!(prior->extra&(SX_VIDEO|SX_AUDIO))))){
                s->out->history_skipped++;break;
            }
            /* Reusing the same inventory still requires a fresh handle check. */
            if(a==s->a||a->entries==s->a->entries){
                SReader rd;
                if(!sem_open(s,i,&rd)||!sem_close(&rd)){s->out->history_skipped++;break;}
            }
            r->format=prior->format;r->evidence|=SE_HEADER|(prior->evidence&SE_LAYOUT);
            r->extra|=SX_CACHED|(prior->extra&(SX_VIDEO|SX_AUDIO|SX_BMFF));
            s->out->history_hits++;break;
        }
    }
end:
    free(idx);
}
