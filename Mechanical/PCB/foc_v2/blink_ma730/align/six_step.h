#pragma once
#include "limits.h"
enum { SECTORS=6, BLOCKS=50 };
static const unsigned char pair[SECTORS][2]={
    {0,1},{0,2},{1,2},{1,0},{2,0},{2,1}
};
// Require both shunts to resolve opposite current above the noise floor.
// Each argument is an average in mA over the complete eight-pulse block.
static inline int resolved(int src,int sink,int idle)
{
    return src>=60 && sink<=-60 && magnitude(src+sink)<=40 && magnitude(idle)<=40;
}
