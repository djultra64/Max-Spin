/* Vulkan exhibition shaders. Own work by djultra64. */
#define PC_SELECTOR_GLSL(...) "#version 450\n" #__VA_ARGS__
static const char selector_vert[]=PC_SELECTOR_GLSL(
layout(push_constant) uniform Draw { vec4 box; vec4 uv; vec4 tint; vec4 params; } q;
layout(location=0) out vec2 point;
layout(location=1) out vec2 st;
void main(){
    st = vec2(gl_VertexIndex & 1, gl_VertexIndex >> 1);
    point = q.box.xy + st * q.box.zw;
    point.x += q.params.y * (0.5 - st.y);
    gl_Position = vec4(point/vec2(640,360)-1.,0.,1.);
}
);
static const char selector_frag[]=PC_SELECTOR_GLSL(
layout(binding=0) uniform sampler2D tex;
layout(push_constant) uniform Draw { vec4 box; vec4 uv; vec4 tint; vec4 params; } q;
layout(location=0) in vec2 point;
layout(location=1) in vec2 st;
layout(location=0) out vec4 color;

void main(){
    if(q.params.w>0. && (point.y<244. || point.y>555.)) discard;
    int kind=int(q.params.x);
    vec2 size=vec2(textureSize(tex,0));
    vec2 p=point;
    float x=p.x,y=p.y;
    float line=y+x*.05241;
    vec2 src=q.uv.xy + q.uv.zw*st;
    if(kind==0) {
        // Retain the title, current controller family and action prompts.
        // The shared Menu geometry already extends both stripes.
        if(line<131.) {
            if (line>113. && x>103. && x<244.) p=vec2(x,110.-x*.05241);
            if (y>95. && x>242. && x<590.) p=vec2(78.+x*.06,line-6.);
        } else if (line>=653.) {
            if (x>974. && y<619.) p.y=627.;
        } else {
            color=vec4(.027,.015,.023,1.);
            return;
        }
        float band=1.-smoothstep(129.,131.,line)+smoothstep(653.,655.,line);
        color=vec4(mix(vec3(.027,.015,.023),texture(tex,p/vec2(1280,720)).rgb,band),1.);
        return;
    }
    if(kind==1) {
        if (line<139. || line>=636.) discard;
        vec2 t=vec2(x/1280.,(y-26.)/682.);
        vec3 bg=texture(tex,(vec2(512.5,.5)+t*511.)/size).rgb;
        color=vec4(bg,smoothstep(139.,140.,line)*(1.-smoothstep(635.,636.,line)));
        return;
    }
    color=q.tint;
    if(kind==2) return;
    if(kind==3 || kind==4) {
        bool red=kind==3;
        vec3 lip=red?vec3(1.,.63,.25):vec3(.52,.88,1.);
        vec3 light=red?vec3(.87,.19,.07):vec3(.05,.46,.76);
        vec3 dark=red?vec3(.55,.027,.035):vec3(.04,.16,.45);
        float t=st.y;
        vec3 shade=mix(light,dark,smoothstep(.19,.66,t));
        shade=mix(shade,lip,1.-smoothstep(0.,.20,t));
        color.rgb*=mix(shade,light,.55*smoothstep(.71,1.,t));
        return;
    }
    if(kind==5) {
        float t=st.y;
        vec3 chrome=mix(vec3(.91,.87,.83),vec3(.6,.6,.59),smoothstep(0.,.14,t));
        chrome=mix(chrome,vec3(.36,.36,.35),smoothstep(.14,.51,t));
        chrome=mix(chrome,vec3(.17,.16,.17),smoothstep(.51,.57,t));
        color.rgb=chrome+.09*smoothstep(.57,.98,t);
        return;
    }
    if(kind==6) {
        color=texture(tex,(src.xy+.5-st)/size)*q.tint;
        if(q.params.z>0. && st.x>.50)color.a*=.28;
        return;
    }
    if(kind==7) {
        // The font sheet contains straight alpha. Use the same bearings for
        // all colours, with one small shadow for contrast over the court.
        vec2 uv=src/size;
        float a=texture(tex,uv).a;
        vec2 shadow=(src-vec2(2.1,3.1))/size;
        float b=texture(tex,shadow).a*step(2.1,src.x-q.uv.x)*step(3.1,src.y-q.uv.y);
        float opacity=a+(1.-a)*b*.87;
        color=vec4(q.tint.rgb*a/max(opacity,.001),q.tint.a*opacity);
        return;
    }
    if(kind==8) {
        vec2 v=st*2.-1.;
        if(q.params.z==1.)v.x=-v.x;
        if(q.params.z==2.)v=vec2(-v.y,v.x);
        if(q.params.z==3.)v=v.yx;
        float edge=abs(v.x+abs(v.y)*.97-.36);
        if(edge>.52)discard;
        color.rgb*=1.-smoothstep(.16,.31,edge);
    }
}
);
#undef PC_SELECTOR_GLSL
