#include <errno.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define PRODUCT "t32-ld"
#define VERSION "0.0.2"
#define MAX_OBJECTS 4096u
#define MAX_ARCHIVES 256u
#define MAX_GLOBALS 8192u
#define SEC_UNDEF 0u
#define SEC_ABS 0xffffffffu
#define SEC_PROGBITS 1u
#define SEC_NOBITS 2u
#define BIND_LOCAL 0u
#define BIND_GLOBAL 1u
#define R_T32_ABS32 1u
#define R_T32_TARGET32 2u
#define R_T32_ADDR32 3u

typedef struct { uint32_t name_off,type,flags,align,size,data_off,res0,res1; uint32_t final_addr; } Section;
typedef struct { uint32_t name_off,sec,value,size; uint8_t bind,type; uint16_t flags; uint32_t reserved; } Symbol;
typedef struct { uint32_t sec,off,sym,type; int32_t addend; } Reloc;
typedef struct {
    char *path; uint8_t *data; size_t size; const char *strings; uint32_t strings_size;
    Section *sections; uint32_t section_count; Symbol *symbols; uint32_t symbol_count;
    Reloc *relocs; uint32_t reloc_count;
} Object;
typedef struct { const char *name; Object *obj; uint32_t sym_index; } Global;

typedef struct {
    const char *output; const char *map; const char *entry;
    uint32_t text_addr, data_addr; int data_explicit;
    const char **inputs; uint32_t input_count;
} Options;

static void die(const char *msg){ fprintf(stderr,"%s: error: %s\n",PRODUCT,msg); exit(1); }
static void die_file(const char *path,const char *msg){ fprintf(stderr,"%s: error: %s: %s\n",PRODUCT,path,msg); exit(1); }
static uint16_t rd16(const uint8_t*p){return (uint16_t)p[0]|((uint16_t)p[1]<<8);}
static uint32_t rd32(const uint8_t*p){return (uint32_t)p[0]|((uint32_t)p[1]<<8)|((uint32_t)p[2]<<16)|((uint32_t)p[3]<<24);}
static void wr32(uint8_t*p,uint32_t v){p[0]=(uint8_t)v;p[1]=(uint8_t)(v>>8);p[2]=(uint8_t)(v>>16);p[3]=(uint8_t)(v>>24);}
static uint32_t align_up(uint32_t v,uint32_t a){ if(!a||(a&(a-1u))) die("invalid section alignment"); if(v>0xffffffffu-(a-1u)) die("address overflow"); return (v+a-1u)&~(a-1u); }
static int range_ok(size_t total,uint32_t off,uint64_t len){return (uint64_t)off+len<=total;}
static char *dupstr(const char*s){size_t n=strlen(s)+1;char*p=(char*)malloc(n);if(!p)die("out of memory");memcpy(p,s,n);return p;}
static const char *obj_string(Object*o,uint32_t off){const char *s;const void *z;if(off>=o->strings_size)die_file(o->path,"string offset outside string table");s=o->strings+off;z=memchr(s,0,o->strings_size-off);if(!z)die_file(o->path,"unterminated string table entry");return s;}
static uint8_t *read_file(const char*path,size_t*size){FILE*f=fopen(path,"rb");long n;uint8_t*b;if(!f)die_file(path,strerror(errno));if(fseek(f,0,SEEK_END)|| (n=ftell(f))<0 || fseek(f,0,SEEK_SET)){fclose(f);die_file(path,"cannot size file");}b=(uint8_t*)malloc(n?(size_t)n:1);if(!b){fclose(f);die("out of memory");}if(n&&fread(b,1,(size_t)n,f)!=(size_t)n){fclose(f);free(b);die_file(path,"cannot read file");}fclose(f);*size=(size_t)n;return b;}

static Object parse_object_data(const char*path,uint8_t*data,size_t size){Object o;uint32_t sc,syc,rc,so,syo,ro,stro,strsz,i;memset(&o,0,sizeof(o));o.path=dupstr(path);o.data=data;o.size=size;if(o.size<48)die_file(path,"truncated T32OBJ header");if(memcmp(o.data,"T32OBJ\0\0",8))die_file(path,"invalid T32OBJ magic");if(rd16(o.data+8)!=1)die_file(path,"unsupported T32OBJ major version");if(rd32(o.data+12)!=1)die_file(path,"unsupported T32OBJ flags");sc=rd32(o.data+16);syc=rd32(o.data+20);rc=rd32(o.data+24);so=rd32(o.data+28);syo=rd32(o.data+32);ro=rd32(o.data+36);stro=rd32(o.data+40);strsz=rd32(o.data+44);if(!sc||!syc)die_file(path,"missing null section or symbol");if(!range_ok(o.size,so,(uint64_t)sc*32)||!range_ok(o.size,syo,(uint64_t)syc*24)||!range_ok(o.size,ro,(uint64_t)rc*20)||!range_ok(o.size,stro,strsz))die_file(path,"object table outside file");o.section_count=sc;o.symbol_count=syc;o.reloc_count=rc;o.strings=(const char*)o.data+stro;o.strings_size=strsz;o.sections=(Section*)calloc(sc,sizeof(Section));o.symbols=(Symbol*)calloc(syc,sizeof(Symbol));o.relocs=(Reloc*)calloc(rc?rc:1,sizeof(Reloc));if(!o.sections||!o.symbols||!o.relocs)die("out of memory");for(i=0;i<sc;i++){const uint8_t*p=o.data+so+i*32;Section*s=&o.sections[i];s->name_off=rd32(p);s->type=rd32(p+4);s->flags=rd32(p+8);s->align=rd32(p+12);s->size=rd32(p+16);s->data_off=rd32(p+20);s->res0=rd32(p+24);s->res1=rd32(p+28);if(s->res0||s->res1)die_file(path,"nonzero reserved section field");if(i&&(!s->align||(s->align&(s->align-1u))))die_file(path,"invalid section alignment");if(s->type==SEC_PROGBITS&&!range_ok(o.size,s->data_off,s->size))die_file(path,"section data outside file");if(s->type!=SEC_PROGBITS&&s->type!=SEC_NOBITS&&i)die_file(path,"unsupported section type");(void)obj_string(&o,s->name_off);}for(i=0;i<syc;i++){const uint8_t*p=o.data+syo+i*24;Symbol*s=&o.symbols[i];s->name_off=rd32(p);s->sec=rd32(p+4);s->value=rd32(p+8);s->size=rd32(p+12);s->bind=p[16];s->type=p[17];s->flags=rd16(p+18);s->reserved=rd32(p+20);if(s->flags||s->reserved)die_file(path,"nonzero reserved symbol field");if(s->sec!=SEC_UNDEF&&s->sec!=SEC_ABS&&s->sec>=sc)die_file(path,"symbol section index outside table");(void)obj_string(&o,s->name_off);}for(i=0;i<rc;i++){const uint8_t*p=o.data+ro+i*20;Reloc*r=&o.relocs[i];r->sec=rd32(p);r->off=rd32(p+4);r->sym=rd32(p+8);r->type=rd32(p+12);r->addend=(int32_t)rd32(p+16);if(!r->sec||r->sec>=sc)die_file(path,"relocation section index outside table");if(r->sym>=syc)die_file(path,"relocation symbol index outside table");if(r->type<R_T32_ABS32||r->type>R_T32_ADDR32)die_file(path,"unsupported relocation type");if((uint64_t)r->off+4u>o.sections[r->sec].size)die_file(path,"relocation offset outside section");}return o;}
static int section_kind(Object*o,uint32_t idx){const char*n=obj_string(o,o->sections[idx].name_off);if(!strcmp(n,".text"))return 1;if(!strcmp(n,".data"))return 2;if(!strcmp(n,".bss"))return 3;die_file(o->path,"unsupported section name");return 0;}
static const char *sym_name(Object*o,uint32_t i){return obj_string(o,o->symbols[i].name_off);}
static uint32_t symbol_address(Object*o,uint32_t i,Global*g,uint32_t gc){Symbol*s=&o->symbols[i];uint32_t j;if(s->sec==SEC_ABS)return s->value;if(s->sec!=SEC_UNDEF){if(s->value>o->sections[s->sec].size)die_file(o->path,"symbol value outside section");return o->sections[s->sec].final_addr+s->value;}for(j=0;j<gc;j++)if(!strcmp(g[j].name,sym_name(o,i))){Symbol*d=&g[j].obj->symbols[g[j].sym_index];return d->sec==SEC_ABS?d->value:g[j].obj->sections[d->sec].final_addr+d->value;}fprintf(stderr,"%s: error: undefined symbol '%s' referenced by %s\n",PRODUCT,sym_name(o,i),o->path);exit(1);}

typedef struct { char *name; uint32_t offset,size; int loaded; } ArchiveMember;
typedef struct { char *name; uint32_t member_index; } ArchiveSymbol;
typedef struct {
    char *path; uint8_t *data; size_t size;
    const char *strings; uint32_t strings_size;
    ArchiveMember *members; uint32_t member_count;
    ArchiveSymbol *symbols; uint32_t symbol_count;
} Archive;

static const char *archive_string(Archive*a,uint32_t off){const char*s;const void*z;if(off>=a->strings_size)die_file(a->path,"archive string offset outside string table");s=a->strings+off;z=memchr(s,0,a->strings_size-off);if(!z)die_file(a->path,"unterminated archive string");return s;}
static Archive load_archive(const char*path){Archive a;uint32_t data_off,mc,sc,mto,sto,stro,strsz,i;memset(&a,0,sizeof(a));a.path=dupstr(path);a.data=read_file(path,&a.size);if(a.size<40)die_file(path,"truncated T32AR header");if(memcmp(a.data,"T32AR\0\0\0",8))die_file(path,"invalid T32AR magic");if(rd16(a.data+8)!=1)die_file(path,"unsupported T32AR major version");data_off=rd32(a.data+12);mc=rd32(a.data+16);sc=rd32(a.data+20);mto=rd32(a.data+24);sto=rd32(a.data+28);stro=rd32(a.data+32);strsz=rd32(a.data+36);if(mc>MAX_OBJECTS||sc>MAX_GLOBALS)die_file(path,"archive count too large");if(!range_ok(a.size,mto,(uint64_t)mc*16)||!range_ok(a.size,sto,(uint64_t)sc*8)||!range_ok(a.size,stro,strsz)||data_off>a.size)die_file(path,"archive table outside file");a.strings=(const char*)a.data+stro;a.strings_size=strsz;a.member_count=mc;a.symbol_count=sc;a.members=(ArchiveMember*)calloc(mc?mc:1,sizeof(ArchiveMember));a.symbols=(ArchiveSymbol*)calloc(sc?sc:1,sizeof(ArchiveSymbol));if(!a.members||!a.symbols)die("out of memory");for(i=0;i<mc;i++){const uint8_t*p=a.data+mto+i*16;uint32_t no=rd32(p),off=rd32(p+4),sz=rd32(p+8),res=rd32(p+12);if(res)die_file(path,"nonzero reserved archive member field");if(!range_ok(a.size,off,sz))die_file(path,"archive member outside file");a.members[i].name=dupstr(archive_string(&a,no));a.members[i].offset=off;a.members[i].size=sz;}for(i=0;i<sc;i++){const uint8_t*p=a.data+sto+i*8;uint32_t no=rd32(p),mi=rd32(p+4);if(mi>=mc)die_file(path,"archive symbol member index outside table");a.symbols[i].name=dupstr(archive_string(&a,no));a.symbols[i].member_index=mi;}return a;}
static int has_global(Global*g,uint32_t gc,const char*name){uint32_t i;for(i=0;i<gc;i++)if(!strcmp(g[i].name,name))return 1;return 0;}
static uint32_t build_globals(Object*objs,uint32_t count,Global*g){uint32_t gc=0,i,j,k;for(i=0;i<count;i++)for(j=1;j<objs[i].symbol_count;j++){Symbol*s=&objs[i].symbols[j];if(s->bind!=BIND_GLOBAL||s->sec==SEC_UNDEF)continue;for(k=0;k<gc;k++)if(!strcmp(g[k].name,sym_name(&objs[i],j))){fprintf(stderr,"%s: error: multiple definition of '%s' in %s and %s\n",PRODUCT,g[k].name,g[k].obj->path,objs[i].path);exit(1);}if(gc>=MAX_GLOBALS)die("too many global symbols");g[gc].name=sym_name(&objs[i],j);g[gc].obj=&objs[i];g[gc].sym_index=j;gc++;}return gc;}
static int object_needs_symbol(Object*objs,uint32_t count,Global*g,uint32_t gc,const char*name){uint32_t i,j;if(has_global(g,gc,name))return 0;for(i=0;i<count;i++)for(j=1;j<objs[i].symbol_count;j++){Symbol*s=&objs[i].symbols[j];if(s->bind==BIND_GLOBAL&&s->sec==SEC_UNDEF&&!strcmp(sym_name(&objs[i],j),name))return 1;}return 0;}
static void extract_archive_members(Archive*a,Object*objs,uint32_t*count,Global*g,uint32_t*gc){int progress;do{uint32_t i;progress=0;*gc=build_globals(objs,*count,g);for(i=0;i<a->symbol_count;i++){uint32_t mi=a->symbols[i].member_index;ArchiveMember*m=&a->members[mi];char label[1024];uint8_t*copy;if(m->loaded)continue;if(!object_needs_symbol(objs,*count,g,*gc,a->symbols[i].name))continue;if(*count>=MAX_OBJECTS)die("too many extracted objects");copy=(uint8_t*)malloc(m->size?m->size:1);if(!copy)die("out of memory");if(m->size)memcpy(copy,a->data+m->offset,m->size);snprintf(label,sizeof(label),"%s(%s)",a->path,m->name);objs[*count]=parse_object_data(label,copy,m->size);(*count)++;m->loaded=1;progress=1;*gc=build_globals(objs,*count,g);}}while(progress);}
static uint32_t parse_u32(const char*s){char*e;unsigned long v;errno=0;v=strtoul(s,&e,0);if(errno||e==s||*e||v>0xfffffffful)die("invalid address option");return(uint32_t)v;}
static void usage(FILE*f){fprintf(f,"Usage: %s [options] input... -o output.bin\n\nOptions:\n  -o FILE          output flat binary\n  -Ttext ADDRESS   .text load address (default 0x1000)\n  -Tdata ADDRESS   explicit .data address\n  -Map FILE        write link map\n  -e SYMBOL        entry symbol (default _start)\n  input             T32OBJ .o or T32AR .a\n  --version        print version\n  --help           print help\n",PRODUCT);}
static Options options(int argc,char**argv){Options x;int i;memset(&x,0,sizeof(x));x.text_addr=0x1000;x.entry="_start";x.inputs=(const char**)calloc((size_t)argc,sizeof(char*));if(!x.inputs)die("out of memory");for(i=1;i<argc;i++){if(!strcmp(argv[i],"--help")){usage(stdout);exit(0);}else if(!strcmp(argv[i],"--version")){printf("%s %s\n",PRODUCT,VERSION);exit(0);}else if(!strcmp(argv[i],"-o")&&i+1<argc)x.output=argv[++i];else if(!strcmp(argv[i],"-Map")&&i+1<argc)x.map=argv[++i];else if(!strcmp(argv[i],"-e")&&i+1<argc)x.entry=argv[++i];else if(!strcmp(argv[i],"-Ttext")&&i+1<argc)x.text_addr=parse_u32(argv[++i]);else if(!strcmp(argv[i],"-Tdata")&&i+1<argc){x.data_addr=parse_u32(argv[++i]);x.data_explicit=1;}else if(argv[i][0]=='-'){usage(stderr);exit(2);}else x.inputs[x.input_count++]=argv[i];}if(!x.output||!x.input_count){usage(stderr);exit(2);}if(x.input_count>MAX_OBJECTS)die("too many input objects");return x;}

int main(int argc,char**argv){Options opt=options(argc,argv);Object*objs=(Object*)calloc(MAX_OBJECTS,sizeof(Object));Global*globals=(Global*)calloc(MAX_GLOBALS,sizeof(Global));Archive*archives=(Archive*)calloc(MAX_ARCHIVES,sizeof(Archive));uint32_t object_count=0,archive_count=0,gc=0,i,j,cursor,text_end,data_start,data_end,bss_start,bss_end,image_base,image_end,image_size;uint8_t*image;FILE*f,*mf=NULL;int entry_found=0;uint32_t entry_addr=0;if(!objs||!globals||!archives)die("out of memory");
    /* Process inputs left to right. Direct objects are included immediately. Archives extract only members needed by unresolved symbols visible at that point. */
    for(i=0;i<opt.input_count;i++){size_t n;uint8_t*probe=read_file(opt.inputs[i],&n);if(n>=8&&!memcmp(probe,"T32OBJ\0\0",8)){if(object_count>=MAX_OBJECTS)die("too many input objects");objs[object_count++]=parse_object_data(opt.inputs[i],probe,n);gc=build_globals(objs,object_count,globals);}else if(n>=8&&!memcmp(probe,"T32AR\0\0\0",8)){free(probe);if(archive_count>=MAX_ARCHIVES)die("too many input archives");archives[archive_count]=load_archive(opt.inputs[i]);extract_archive_members(&archives[archive_count],objs,&object_count,globals,&gc);archive_count++;}else{free(probe);die_file(opt.inputs[i],"input is neither T32OBJ nor T32AR");}}
    gc=build_globals(objs,object_count,globals);
    /* Place text. */
    cursor=opt.text_addr;for(i=0;i<object_count;i++)for(j=1;j<objs[i].section_count;j++)if(section_kind(&objs[i],j)==1){cursor=align_up(cursor,objs[i].sections[j].align);objs[i].sections[j].final_addr=cursor;cursor+=objs[i].sections[j].size;}text_end=cursor;
    data_start=opt.data_explicit?opt.data_addr:align_up(text_end,4);if(data_start<text_end)die("section placement overlap between .text and .data");cursor=data_start;for(i=0;i<object_count;i++)for(j=1;j<objs[i].section_count;j++)if(section_kind(&objs[i],j)==2){cursor=align_up(cursor,objs[i].sections[j].align);objs[i].sections[j].final_addr=cursor;cursor+=objs[i].sections[j].size;}data_end=cursor;bss_start=align_up(data_end,4);cursor=bss_start;for(i=0;i<object_count;i++)for(j=1;j<objs[i].section_count;j++)if(section_kind(&objs[i],j)==3){cursor=align_up(cursor,objs[i].sections[j].align);objs[i].sections[j].final_addr=cursor;cursor+=objs[i].sections[j].size;}bss_end=cursor;
    image_base=opt.text_addr;image_end=data_end;if(image_end<image_base)die("invalid output image range");image_size=image_end-image_base;image=(uint8_t*)calloc(image_size?image_size:1,1);if(!image)die("out of memory");
    /* Copy PROGBITS. */
    for(i=0;i<object_count;i++)for(j=1;j<objs[i].section_count;j++){Section*s=&objs[i].sections[j];if(s->type==SEC_PROGBITS&&s->size){uint32_t off=s->final_addr-image_base;if((uint64_t)off+s->size>image_size)die("section outside output image");memcpy(image+off,objs[i].data+s->data_off,s->size);}}
    /* Apply relocations. */
    for(i=0;i<object_count;i++)for(j=0;j<objs[i].reloc_count;j++){Reloc*r=&objs[i].relocs[j];uint32_t S=symbol_address(&objs[i],r->sym,globals,gc);int64_t v=(int64_t)(uint64_t)S+(int64_t)r->addend;uint32_t patch=objs[i].sections[r->sec].final_addr-image_base+r->off;if(v<0||v>0xffffffffLL)die_file(objs[i].path,"relocation result outside 32 bits");if((uint64_t)patch+4>image_size)die_file(objs[i].path,"relocation patch outside output image");wr32(image+patch,(uint32_t)v);}
    for(i=0;i<gc;i++)if(!strcmp(globals[i].name,opt.entry)){entry_addr=symbol_address(globals[i].obj,globals[i].sym_index,globals,gc);entry_found=1;break;}
    f=fopen(opt.output,"wb");if(!f)die_file(opt.output,strerror(errno));if(image_size&&fwrite(image,1,image_size,f)!=image_size){fclose(f);die_file(opt.output,"write failed");}fclose(f);
    if(opt.map){mf=fopen(opt.map,"w");if(!mf)die_file(opt.map,strerror(errno));fprintf(mf,"T32 Link Map\n\n.text  0x%08X  0x%08X\n.data  0x%08X  0x%08X\n.bss   0x%08X  0x%08X\n\nInputs:\n",opt.text_addr,text_end-opt.text_addr,data_start,data_end-data_start,bss_start,bss_end-bss_start);for(i=0;i<object_count;i++)fprintf(mf,"%s\n",objs[i].path);fprintf(mf,"\nSymbols:\n");for(i=0;i<gc;i++){uint32_t a=symbol_address(globals[i].obj,globals[i].sym_index,globals,gc);fprintf(mf,"0x%08X  GLOBAL  %s\n",a,globals[i].name);}fprintf(mf,"\nEntry:\n");if(entry_found)fprintf(mf,"0x%08X  %s\n",entry_addr,opt.entry);else fprintf(mf,"not found  %s\n",opt.entry);fclose(mf);}
    printf("linked %u object%s",object_count,object_count==1?"":"s");if(archive_count)printf(" from %u archive%s",archive_count,archive_count==1?"":"s");printf(" -> %s\n",opt.output);printf("text=0x%08X data=0x%08X bss=0x%08X\n",opt.text_addr,data_start,bss_start);if(entry_found)printf("entry %s=0x%08X\n",opt.entry,entry_addr);return 0;
}
