#include "private.h"
/* Final evidence validator. Format, declared membership and purpose are
   independent axes. A candidate alone (including either model) never passes. */
unsigned sem_direct(const SRun *s,uint32_t i)
{
    const SemFile *r=&s->out->rows[i];uint32_t b=r->evidence;
    if(sem_cache_pair(s,i))return SEM_CACHE;
    switch(r->format){
    case SF_PE:
        if((b&(SE_BINARY_EXE|SE_BINARY_DLL))&&(b&SE_LAYOUT))return SEM_RUNTIME;
        if((b&SE_BINARY_DLL)&&(b&SE_WHEEL)&&r->member)return SEM_RUNTIME;
        break;
    case SF_GGUF:if(b&SE_LAYOUT)return SEM_WEIGHTS;break;
    case SF_TENSOR:if(b&SE_INDEX)return SEM_WEIGHTS;break;
    case SF_PYC:if(b&SE_SOURCE)return SEM_CACHE;break;
    case SF_VMDK:case SF_VHDX:case SF_VDI:case SF_QCOW:case SF_VHD:return SEM_DISK;
    case SF_CHROME_PACK:case SF_ICU:case SF_MO:case SF_FSB:
    case SF_UASSET:case SF_FASTFILE:case SF_KAPI:case SF_RPF:case SF_BHD:return SEM_ASSETS;
    case SF_VPK_DATA:case SF_UCAS:case SF_UTOC:if(b&SE_INDEX)return SEM_ASSETS;break;
    case SF_UNITY_STREAM:
        if((b&SE_INDEX)&&r->peer&&r->peer<=s->out->count&&
           s->out->rows[r->peer-1].format==SF_SERIALIZED&&!sem_bad(s->out->rows+r->peer-1))return SEM_ASSETS;
        break;
    case SF_PGZP:case SF_FEV:if(b&SE_LAYOUT)return SEM_ASSETS;break;
    case SF_PAK:case SF_SERIALIZED:case SF_UNITY:case SF_VPK:case SF_GODOT:return SEM_ASSETS;
    case SF_BINK:
        if(r->context){
            const SemLocation *loc=&s->out->dirs[sd(s,i)].loc;
            if(s->opt.legacy_layers||((r->checks&SV_DECLARED)&&!(r->checks&SV_STAGED_CONFLICT))||
               (loc->group==SG_GAME&&loc->trust==ST_CHECKED&&(loc->attributes&SD_ASSETS)&&
               !(loc->attributes&(SD_SAVE|SD_MOD|SD_VENDOR|SD_PROTECTED|SD_EXCLUDE))))return SEM_ASSETS;
        }
        break;
    case SF_SQLITE:return SEM_DATABASE;
    case SF_MDMP:if(b&SE_LAYOUT)return SEM_LOGS;break;
    case SF_PDF:case SF_WORD:case SF_EXCEL:case SF_SLIDES:
    case SF_ODT:case SF_ODS:case SF_ODP:case SF_PPT:case SF_DOC:case SF_XLS:case SF_EPUB:return SEM_DOCUMENT;
    case SF_ZIP:
        if(eq(sf(s,i)->extension,L"zip")||eq(sf(s,i)->extension,L"whl"))return SEM_PACKAGE;
        break;
    case SF_ASAR:case SF_GZIP:case SF_7Z:case SF_RAR:case SF_XZ:return SEM_PACKAGE;
    case SF_PYTHON:
        if((b&SE_SOURCE)&&(b&SE_LAYOUT)&&eq(sf(s,i)->extension,L"py"))return SEM_CODE;
        break;
    default:break;
    }
    return SEM_UNKNOWN;
}
/* Independence from the scorer: every accepted proposal needs a separate
   structure or membership predicate. These never use learned logits. */
bool sem_permitted(const SRun *s,uint32_t i,unsigned role)
{
    const SemFile *r=s->out->rows+i;
    const SemDir *d=s->out->dirs+sd(s,i);
    const DsvmFile *f=sf(s,i);
    if(s->opt.metadata_only||sem_bad(r)||role>=8||!(r->candidates&SBIT(role))||
       !f->logical_bytes||!r->rule||s->opt.mode==SEM_BASIC)return false;
    if((r->evidence&SE_VENDOR)&&!r->member)return false;
    if((r->evidence&SE_MIXED)&&!(r->evidence&(SE_SUBGROUP|SE_WHEEL|SE_PE_PRODUCT)))return false;
    switch(role){
    case SEM_CODE:
        return (r->evidence&SE_WHEEL)&&(r->evidence&SE_LAYOUT)&&r->member&&
            (eq(f->extension,L"py")||eq(f->extension,L"pyi")||eq(f->extension,L"js"));
    case SEM_RUNTIME:
        return r->format==SF_PE&&(r->evidence&(SE_BINARY_EXE|SE_BINARY_DLL))&&
            ((r->evidence&(SE_PATH|SE_WHEEL))||r->context);
    case SEM_CACHE:
        return r->format==SF_PYC&&(r->evidence&SE_PATH)&&d->hint==SEM_CACHE&&
            eq(dname(s,sd(s,i)),L"__pycache__");
    case SEM_WEIGHTS:
        return r->format==SF_TENSOR&&(r->evidence&SE_PATH)&&d->hint==SEM_WEIGHTS&&
            d->sibling==SEM_WEIGHTS&&eq(f->name,L"model.safetensors");
    case SEM_ASSETS:
        return r->format>=SF_PNG&&r->format<=SF_DDS&&
            (r->evidence&SE_PATH)&&d->hint==SEM_ASSETS&&(r->context||r->member);
    case SEM_SETTINGS:
        if(!(eq(f->name,L"config.json")||eq(f->name,L"tokenizer_config.json")||
             eq(f->name,L"generation_config.json")))return false;
        return (r->evidence&SE_LAYOUT)&&(d->signals&SBIT(SEM_WEIGHTS))&&d->sibling==SEM_WEIGHTS&&d->scene==SC_AI;
    default:return false;
    }
}
void sem_validate(SRun *s)
{
    DsvmSemantic *o=s->out;
    for(uint32_t i=0;i<o->count;i++){
        if(!(i%512)&&!sem_tick(s,SEM_VALIDATE,i,o->count))return;
        SemFile *r=o->rows+i;
        uint32_t b=r->evidence;
        if(s->review&&!sem_focused(s,i))continue;
        r->purpose=SEM_UNKNOWN;
        if(b&SE_CHANGED){r->format=0;r->member=0;r->product=0;r->reason=SR_CHANGED;continue;}
        if(b&SE_OWNER_CLASH)r->member=0;
        if(b&(SE_CLASH|SE_OWNER_CLASH)){r->reason=SR_CONFLICT;continue;}
        if(b&(SE_DENIED|SE_WEAK_ID|SE_ALIAS)){r->reason=SR_UNREADABLE;continue;}
        if(b&SE_LIMIT){r->reason=SR_BUDGET;continue;}
        if(b&SE_INVALID){r->reason=SR_CONFLICT;continue;}
        if(b&SE_OPAQUE){r->reason=SR_UNSUPPORTED;continue;}
        if(s->opt.metadata_only){r->reason=SR_WEAK;continue;}
        unsigned answer=sem_direct(s,i);
        if(answer!=SEM_UNKNOWN)r->origin=1;
        if(answer==SEM_UNKNOWN){
            answer=sem_supported(s,i);
            if(answer!=SEM_UNKNOWN){o->context_accepted++;r->origin=2;}
        }
        if(b&SE_SO_PASS){
            o->so_pass++;
            if(answer==SEM_UNKNOWN&&sem_permitted(s,i,r->proposal)){
                answer=r->proposal;o->so_accepted++;r->origin=3;
            }
        }
        if((b&SE_LRM)&&r->lrm_pass){
            o->lrm_pass++;
            if(answer==SEM_UNKNOWN&&sem_permitted(s,i,r->lrm_role)){
                answer=r->lrm_role;o->lrm_accepted++;r->origin=4;
            }
        }
        if(answer<SEM_ROLE_COUNT){
            r->purpose=(uint8_t)answer;r->evidence|=SE_VERIFIED;r->reason=SR_VERIFIED;
        }else if(!r->rule)r->reason=SR_UNSUPPORTED;
        else if(r->format==SF_BLEND)r->reason=SR_OUTSIDE;
        else if(b&SE_MIXED)r->reason=SR_MIXED;
        else if(r->candidates&(r->candidates-1))r->reason=SR_AMBIGUOUS;
        else r->reason=SR_MISSING;
    }
}
