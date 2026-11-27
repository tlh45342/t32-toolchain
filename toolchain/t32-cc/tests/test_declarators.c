#include "../src/declarators.h"
#include <assert.h>
#include <stdio.h>
#include <string.h>

#define I(x) {DECL_IDENTIFIER, x, 0}
#define N(x) {DECL_NUMBER, NULL, x}
#define S {DECL_STAR, NULL, 0}
#define L {DECL_LPAREN, NULL, 0}
#define R {DECL_RPAREN, NULL, 0}
#define B {DECL_LBRACKET, NULL, 0}
#define E {DECL_RBRACKET, NULL, 0}
#define C {DECL_COMMA, NULL, 0}
#define Z {DECL_SEMICOLON, NULL, 0}

static type_id parse(type_table *t, symbol_table *s,
                     const decl_token *tokens, size_t count, const char *name)
{
    decl_result result;
    assert(decl_parse(t, s, tokens, count, &result) == DECL_OK);
    assert(!strcmp(result.name, name));
    assert(result.consumed == count - 1);
    return result.type;
}
#define PARSE(t,s,a,name) parse(t,s,a,sizeof(a)/sizeof((a)[0]),name)

int main(void)
{
    type_table *t = type_table_create();
    symbol_table *s = symbols_create();
    assert(t && s);
    type_id i = type_builtin(t, TYPE_INT);
    type_id c = type_builtin(t, TYPE_CHAR);
    decl_token simple[] = {I("int"), I("x"), Z};
    assert(PARSE(t,s,simple,"x") == i);
    decl_token pointer_array[] = {I("int"), S, I("a"), B, N(3), E, Z};
    type_id a = PARSE(t,s,pointer_array,"a");
    assert(type_kind_of(t,a) == TYPE_ARRAY);
    assert(type_array_length(t,a) == 3);
    assert(type_element(t,a) == type_pointer(t,i));
    decl_token array_pointer[] = {I("int"), L, S, I("a"), R, B, N(3), E, Z};
    type_id p = PARSE(t,s,array_pointer,"a");
    assert(type_kind_of(t,p) == TYPE_POINTER);
    assert(type_referent(t,p) == type_array(t,i,3));
    assert(a != p);
    decl_token function[] = {I("int"), I("sum"), L,
                             I("int"), I("a"), C,
                             I("char"), S, I("p"), R, Z};
    type_id f = PARSE(t,s,function,"sum");
    assert(type_kind_of(t,f) == TYPE_FUNCTION);
    assert(type_layout(t,f,NULL,NULL) == TYPE_ERR_INCOMPLETE);
    decl_token fp[] = {I("int"), L, S, I("cb"), R, L,
                       I("int"), R, Z};
    type_id callback = PARSE(t,s,fp,"cb");
    assert(type_kind_of(t,callback) == TYPE_POINTER);
    assert(type_kind_of(t,type_referent(t,callback)) == TYPE_FUNCTION);
    assert(symbols_bind(s,"count_t",SYMBOL_TYPEDEF,i,0) == SYMBOL_OK);
    decl_token alias[] = {I("count_t"), S, I("value"), Z};
    assert(PARSE(t,s,alias,"value") == type_pointer(t,i));
    type_id node = type_tag(t,TYPE_STRUCT,"Node");
    assert(symbols_bind_tag(s,"Node",TYPE_STRUCT,node) == SYMBOL_OK);
    decl_token tag[] = {I("struct"), I("Node"), S, I("next"), Z};
    assert(PARSE(t,s,tag,"next") == type_pointer(t,node));
    decl_token incomplete[] = {I("char"), I("buffer"), B, E, Z};
    type_id open = PARSE(t,s,incomplete,"buffer");
    assert(type_kind_of(t,open) == TYPE_ARRAY);
    assert(!type_is_complete(t,open));
    assert(type_element(t,open) == c);
    decl_token invalid[] = {I("int"), I("a"), B, N(0), E, Z};
    decl_result result;
    assert(decl_parse(t,s,invalid,6,&result) == DECL_TYPE_ERROR);
    assert(symbols_enter(s) == SYMBOL_OK);
    assert(symbols_bind(s,"count_t",SYMBOL_OBJECT,c,0) == SYMBOL_OK);
    assert(decl_parse(t,s,alias,4,&result) == DECL_TYPE_ERROR);
    assert(symbols_leave(s) == SYMBOL_OK);
    assert(PARSE(t,s,alias,"value") == type_pointer(t,i));
    symbols_destroy(s);
    type_table_destroy(t);
    puts("PASS C-01D declaration specifiers and declarator precedence");
    return 0;
}
