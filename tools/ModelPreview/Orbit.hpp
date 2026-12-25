#pragma once
#include <windowsx.h>
#include <io.h>
#include <fcntl.h>
#include <gl/GL.h>
#pragma comment(lib,"opengl32.lib")
#pragma comment(lib,"user32.lib")
#pragma comment(lib,"gdi32.lib")

namespace orbit {
struct View {
    float yaw=0,pitch=0,zoom=1,x=0,y=0;
    bool head=false,wear=true;
};
struct Scene {
    ExternalRig& rig;
    std::map<fs::path,GLuint> ids;
    View v;
    POINT last{};
    HDC dc{};
    int width=640,height=720;
    float cy=0,size=0,span=0;

    bool software=false;
    struct Scaled { size_t part,index; RigPoint position,delta; };
    std::vector<Scaled> scaled;
    float scale=1;
    void weights(const fs::path& dir){
        scaled.clear();scale=1;
        std::ifstream in(dir/"scale.bin",std::ios::binary);
        if(!in)return;
        RigPoint anchor;
        in.read(reinterpret_cast<char*>(anchor.data()),12);
        for(auto x:anchor)if(!in||!(std::abs(x)<1000))throw std::runtime_error("Preview pivot");
        for(size_t i=0;i<rig.parts.size();++i){
            auto& vertices=rig.parts[i].vertices;
            std::vector<float> w(vertices.size());
            if(!in.read(reinterpret_cast<char*>(w.data()),w.size()*4))throw std::runtime_error("Preview weights");
            for(size_t j=0;j<w.size();++j)if(w[j]!=0){
                if(!(w[j]>=0&&w[j]<=1.01f))throw std::runtime_error("Preview influence");
                auto d=vertices[j];
                for(int k=0;k<3;k++)d[k]=(d[k]-anchor[k])*w[j];
                scaled.push_back({i,j,vertices[j],d});
            }
        }
        if(in.peek()!=EOF)throw std::runtime_error("Unexpected preview weights");
    }
    void resizeHead(float value){
        if(value==scale)return;
        for(auto& p:scaled){
            auto& v=rig.parts[p.part].vertices[p.index];
            for(int k=0;k<3;k++)v[k]=p.position[k]+p.delta[k]*(value-1);
        }
        scale=value;
    }
    void upload(PreviewTextures& textures){
        for(auto& [key,id]:ids)glDeleteTextures(1,&id);
        ids.clear();
        span=0;
        float low=10000,high=-10000;
        for(auto& p:rig.parts)for(auto& a:p.vertices){
            low=std::min(low,a[1]); high=std::max(high,a[1]);
            span=std::max(span,2*std::hypot(a[0],a[2]));
        }
        cy=(low+high)/2; size=std::max(.01f,high-low);
        glEnable(GL_TEXTURE_2D);
        glEnable(GL_DEPTH_TEST);
        glDepthFunc(GL_LEQUAL);
        glEnable(GL_ALPHA_TEST);
        glAlphaFunc(GL_GREATER,.35f);
        glEnableClientState(GL_VERTEX_ARRAY);
        glEnableClientState(GL_TEXTURE_COORD_ARRAY);
        glClearColor(.145f,.165f,.21f,1);
        for(auto& [key,t]:textures){
            auto& id=ids[key];
            glGenTextures(1,&id);
            glBindTexture(GL_TEXTURE_2D,id);
            glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_MIN_FILTER,GL_LINEAR);
            glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_MAG_FILTER,GL_LINEAR);
            if(software){
                // GDI Generic exposes OpenGL 1.1 and accepts power-of-two textures.
                auto dimension=[](int n){int x=1;while(x<n&&x<512)x*=2;return x;};
                int w=dimension(t.w),h=dimension(t.h);
                if(w!=t.w||h!=t.h){
                    std::vector<UINT> pixels(w*h);
                    for(int y=0;y<h;y++)for(int x=0;x<w;x++)
                        pixels[y*w+x]=t.pixels[(y*t.h/h)*t.w+x*t.w/w];
                    t.pixels.swap(pixels);t.w=w;t.h=h;
                }
            }
            auto bytes=reinterpret_cast<BYTE*>(t.pixels.data());
            for(size_t i=0;i<t.pixels.size();i++)std::swap(bytes[4*i],bytes[4*i+2]);
            glTexImage2D(GL_TEXTURE_2D,0,GL_RGBA,t.w,t.h,0,GL_RGBA,GL_UNSIGNED_BYTE,bytes);
        }
        textures.clear();
        glMatrixMode(GL_TEXTURE);
        glLoadIdentity(); glTranslatef(0,1,0); glScalef(1,-1,1);
    }
    void draw(){
        glViewport(0,0,width,height);
        glClear(GL_COLOR_BUFFER_BIT|GL_DEPTH_BUFFER_BIT);
        glMatrixMode(GL_PROJECTION); glLoadIdentity();
        float aspect=float(width)/height;
        float h=(v.head?.16f*size*std::max(1.f,1/aspect):.54f*std::max(size,span/aspect))/v.zoom;
        glOrtho(-h*aspect,h*aspect,-h,h,-2*(size+span),2*(size+span));
        glMatrixMode(GL_MODELVIEW); glLoadIdentity();
        glTranslatef(2*h*v.x/height,-2*h*v.y/height,0);
        glRotatef(v.pitch,1,0,0); glRotatef(v.yaw,0,1,0);
        // Unity faces +Z with anatomical left at -X. Reflect before yaw
        // so a positive drag still turns the face toward screen right.
        glScalef(-1,1,1);
        glTranslatef(0,-cy-(v.head?.37f*size:0),0);
        for(auto& p:rig.parts){
            if(!v.wear&&p.meshName=="wear")continue;
            glBindTexture(GL_TEXTURE_2D,ids.at(p.texture));
            glVertexPointer(3,GL_FLOAT,0,p.vertices.data());
            glTexCoordPointer(2,GL_FLOAT,0,p.uv.data());
            glDrawArrays(GL_TRIANGLES,0,GLsizei(p.vertices.size()));
        }
    }
    bool capture(fs::path file){
        draw();
        std::vector<char> rgb(width*height*3);
        glPixelStorei(GL_PACK_ALIGNMENT,1);
        glReadPixels(0,0,width,height,GL_RGB,GL_UNSIGNED_BYTE,rgb.data());
        std::ofstream f(file,std::ios::binary);
        f<<"P6\n"<<width<<" "<<height<<"\n255\n";
        for(int i=height-1;i>=0;i--)f.write(rgb.data()+width*i*3,width*3);
        return f.good()&&glGetError()==GL_NO_ERROR;
    }
};

inline LRESULT CALLBACK proc(HWND wnd,UINT msg,WPARAM key,LPARAM arg){
    auto s=reinterpret_cast<Scene*>(GetWindowLongPtrW(wnd,GWLP_USERDATA));
    if(!s)return DefWindowProcW(wnd,msg,key,arg);
    auto& v=s->v;
    POINT pt{GET_X_LPARAM(arg),GET_Y_LPARAM(arg)};
    switch(msg){
    case WM_ERASEBKGND:return 1;
    case WM_PAINT:{
        PAINTSTRUCT ps;
        BeginPaint(wnd,&ps);
        s->draw();SwapBuffers(s->dc);
        EndPaint(wnd,&ps);return 0;
    }
    case WM_SIZE:
        s->width=std::max(1,int(LOWORD(arg)));s->height=std::max(1,int(HIWORD(arg)));break;
    case WM_LBUTTONDOWN:case WM_RBUTTONDOWN:
        SetCapture(wnd);s->last=pt;return 0;
    case WM_LBUTTONUP:case WM_RBUTTONUP:ReleaseCapture();return 0;
    case WM_MOUSEMOVE:{
        if(GetCapture()!=wnd)return 0;
        float dx=float(pt.x-s->last.x),dy=float(pt.y-s->last.y);s->last=pt;
        if(key&MK_LBUTTON){v.yaw+=dx*.45f;v.pitch+=dy*.45f;}
        else if(key&MK_RBUTTON){v.x+=dx;v.y+=dy;}
        break;
    }
    case WM_MOUSEWHEEL:
        v.zoom=std::clamp(v.zoom*std::pow(1.14f,GET_WHEEL_DELTA_WPARAM(key)/120.f),.15f,25.f);break;
    case WM_LBUTTONDBLCLK:v={};break;
    case WM_KEYDOWN:
        if(key==VK_ESCAPE){PostQuitMessage(0);return 0;}
        if(key==VK_HOME)v={};
        if(key=='F'&&!(arg&(1<<30)))v={!v.head?0.f:v.yaw,0,1,0,0,!v.head,v.wear};
        if(key=='A'&&!(arg&(1<<30)))v.wear=!v.wear;
        break;
    case WM_CLOSE:PostQuitMessage(0);return 0;
    default:return DefWindowProcW(wnd,msg,key,arg);
    }
    InvalidateRect(wnd,nullptr,FALSE);
    return 0;
}

using Reload=int(*)(const fs::path&,ExternalRig&,PreviewTextures&);

// One invisible GL surface for the lifetime of the dressing room. Polling
// would redraw idle scenes, so block on a complete camera request instead.
inline int serve(Scene& s,PreviewTextures& textures,const fs::path& dir,Reload load,bool dynamic){
    if(_isatty(_fileno(stdout))||_setmode(_fileno(stdout),_O_BINARY)<0)return 9;
    s.width=400;s.height=500;
    std::vector<char> frame(s.width*s.height*3);
    glPixelStorei(GL_PACK_ALIGNMENT,1);
    int reload,head;
    auto& v=s.v;
    while(std::cin>>reload>>v.yaw>>v.pitch>>v.zoom>>v.x>>v.y>>head){
        float scale=1;
        if(dynamic&&(!(std::cin>>scale)||!(scale>=.75f&&scale<=1.3f)))return 9;
        if(reload){
            s.rig=ExternalRig{};
            if(int error=load(dir,s.rig,textures))return error;
            s.upload(textures);
            if(dynamic)s.weights(dir);
            for(auto& p:s.rig.parts)std::vector<RigPoint>().swap(p.normals);
        }
        if(s.ids.empty()||!(v.zoom>=.15f&&v.zoom<=25))return 9;
        s.resizeHead(scale);
        v.head=head!=0;
        s.draw();
        glReadPixels(0,0,s.width,s.height,GL_RGB,GL_UNSIGNED_BYTE,frame.data());
        if(glGetError()!=GL_NO_ERROR)return 8;
        for(int row=0;row<s.height/2;++row){
            auto a=frame.begin()+row*s.width*3;
            std::swap_ranges(a,a+s.width*3,frame.begin()+(s.height-1-row)*s.width*3);
        }
        if(!std::cout.write(frame.data(),frame.size()).flush())return 9;
    }
    return 0;
}

inline int run(ExternalRig& rig,PreviewTextures& textures,fs::path dir,bool smoke,Reload reload=nullptr,int backend=0){
    Scene s{rig};
    WNDCLASSW cls{};
    cls.style=CS_OWNDC|CS_DBLCLKS;
    cls.hInstance=GetModuleHandleW(nullptr);cls.lpfnWndProc=proc;
    cls.hCursor=LoadCursorW(nullptr,MAKEINTRESOURCEW(32512));cls.lpszClassName=L"ActorsOrbit";
    if(!RegisterClassW(&cls))return 6;
    auto wnd=CreateWindowW(cls.lpszClassName,L"Actors 3D   ·   左拖旋转   右拖平移   滚轮缩放   F 头部   A 配饰   双击复位",
        WS_OVERLAPPEDWINDOW,CW_USEDEFAULT,CW_USEDEFAULT,760,std::min(850,GetSystemMetrics(SM_CYSCREEN)-70),
        nullptr,nullptr,cls.hInstance,nullptr);
    if(!wnd)return 6;
    s.dc=GetDC(wnd);
    PIXELFORMATDESCRIPTOR fmt{};
    fmt.nSize=sizeof fmt;fmt.nVersion=1;fmt.iPixelType=PFD_TYPE_RGBA;
    fmt.dwFlags=PFD_DRAW_TO_WINDOW|PFD_SUPPORT_OPENGL|PFD_DOUBLEBUFFER;
    fmt.cColorBits=24;fmt.cDepthBits=24;
    int format=ChoosePixelFormat(s.dc,&fmt);
    PIXELFORMATDESCRIPTOR actual{};
    if(backend==2){
        int count=DescribePixelFormat(s.dc,1,sizeof(actual),&actual);
        format=0;
        for(int i=1;i<=count;i++){
            if(!DescribePixelFormat(s.dc,i,sizeof(actual),&actual))continue;
            auto flags=PFD_DRAW_TO_WINDOW|PFD_SUPPORT_OPENGL|PFD_GENERIC_FORMAT;
            if((actual.dwFlags&flags)!=flags||(actual.dwFlags&PFD_GENERIC_ACCELERATED)||
               actual.iPixelType!=PFD_TYPE_RGBA||actual.cColorBits<24||actual.cDepthBits<16)continue;
            format=i;
            if(actual.dwFlags&PFD_DOUBLEBUFFER)break;
        }
    }
    if(!format||!DescribePixelFormat(s.dc,format,sizeof(actual),&actual))return 6;
    s.software=(actual.dwFlags&PFD_GENERIC_FORMAT)&&!(actual.dwFlags&PFD_GENERIC_ACCELERATED);
    if(backend==1&&s.software)return 6;
    if(!SetPixelFormat(s.dc,format,&actual))return 6;
    auto rc=wglCreateContext(s.dc);
    if(!rc||!wglMakeCurrent(s.dc,rc))return 6;
    if(backend){
        auto renderer=glGetString(GL_RENDERER);
        if(!renderer)return 6;
        std::ofstream(dir/"renderer.txt")<<(s.software?"CPU ":"GPU ")<<renderer;
    }
    if(reload)return serve(s,textures,dir,reload,backend!=0);
    s.upload(textures);
    if(glGetError()!=GL_NO_ERROR)return 7;
    SetWindowLongPtrW(wnd,GWLP_USERDATA,LONG_PTR(&s));
    if(smoke){
        if(!s.capture(dir/L"front.ppm"))return 8;
        SendMessageW(wnd,WM_LBUTTONDOWN,0,0);
        SendMessageW(wnd,WM_MOUSEMOVE,MK_LBUTTON,MAKELPARAM(63,30));
        SendMessageW(wnd,WM_LBUTTONUP,0,0);
        SendMessageW(wnd,WM_MOUSEWHEEL,MAKEWPARAM(0,240),0);
        if(!s.capture(dir/L"turn.ppm"))return 8;
        SendMessageW(wnd,WM_KEYDOWN,'F',0);
        if(!s.capture(dir/L"head.ppm"))return 8;
        SendMessageW(wnd,WM_KEYDOWN,'A',0);
        if(!s.capture(dir/L"bare.ppm"))return 8;
        SendMessageW(wnd,WM_LBUTTONDBLCLK,0,0);
        if(!s.capture(dir/L"reset.ppm"))return 8;
    }else{
        ShowWindow(wnd,SW_SHOW);UpdateWindow(wnd);
        std::cout<<"READY"<<std::endl;
        MSG msg;
        while(GetMessageW(&msg,nullptr,0,0)>0){TranslateMessage(&msg);DispatchMessageW(&msg);}
    }
    wglMakeCurrent(nullptr,nullptr);wglDeleteContext(rc);
    ReleaseDC(wnd,s.dc);DestroyWindow(wnd);
    return 0;
}
}
