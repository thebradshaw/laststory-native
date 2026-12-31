// The second piece supplies the only named texture row. Its unused
// colour must never select the matrix, regardless of draw grouping.
void check_projected_pieces() {
    submit_quad(0.f);
    showq.clear();
    mid_mode=true;
    view_ok=true;
    prj_ok=false;
    bp[0x00]=1;
    bp[0x28]=0x40;
    map_src[0]=(1ull<<32)|0x1234;
    xf[0x1012]=1;
    xf[0x103F]=1;
    xf[0x1040]=0;
    xf[0x1050]=0;
    post_prev_ok=0;
    draw_rows=row_named=row_prev_ok=63;
    tags_seen=true;
    for(int j=0;j<12;j++){
       float e=(j%5==0);
       xf[0x500+j]=u32(e);
       xf_real[j]=xf[j]=u32(e);
       xf_real[12+j]=u32(j==3?.50f:e);
       xf[12+j]=u32(j==3?.25f:e);
       view_inv_cur[j]=view_inv_prev[j]=view_half[j]=e;
    }
    auto render=[](bool split,unsigned colour){
       std::vector<uint8_t> buf;
       auto write=[&](auto x){auto p=(const uint8_t*)&x;buf.insert(buf.end(),p,p+sizeof x);};
       write(uint32_t(split?4:8));
       for(int k=0;k<8;k++){
          if(split && k==4)write(uint32_t(4));
          GVtx v{};
          v.mtx[0]=k<4?0:3;
          v.mtx[1]=k<4?60:3;
          v.pos[0]=(k%4==1||k%4==2)?.1f:-.1f;
          v.pos[1]=(k%4>=2)?.1f:-.1f;
          v.pos[2]=-1.f;
          v.col[1][1]=colour;
          write(v);
       }
       draw(0x80,0,buf.data(),split?2:1,8);
       assert(glGetError()==GL_NO_ERROR);
       assert(f32(xb_last[3])==.25f);
    };
    render(false,255);
    render(true,255);
    render(true,0);
    render(true,3);
    mid_mode=false;
    std::puts("PASS projected texture matrix across multiple pieces and unused colour changes");
}
