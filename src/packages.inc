namespace packages{
string file,digest,id,name,version,state;
pid_t worker=0;
bool installing=false;
void run(bool install){
    installing=install;
    state=install?"正在安装…":"正在校验安装包…";
    worker=fork();
    if(!worker){
        int fd=open("/run/glass.pkg",O_CREAT|O_TRUNC|O_WRONLY|O_NOFOLLOW,0600);
        if(fd<0)_exit(3);
        dup2(fd,1);close(fd);
        execl("/usr/bin/python3","python3","-IB","/usr/bin/glass-install",install?"install":"check",file.c_str(),digest.c_str(),nullptr);_exit(2);
    }
    if(worker<0)state="无法启动校验";
    openPage(PACKAGE);
}
void tick(){
    if(worker<=0)return;
    int st=0;if(waitpid(worker,&st,WNOHANG)==0)return;
    worker=0;
    if(st)state=installing?"安装失败，请检查空间和文件":"校验失败，请检查安装包";
    else if(installing)state="安装完成，返回桌面即可打开";
    else{
        ifstream f("/run/glass.pkg");
        getline(f,digest);getline(f,id);getline(f,name);getline(f,version);
        state=digest.size()==64?"":"无效安装包";
    }
    if(installing)inbox::post("应用安装",state,"files");
    unlink("/run/glass.pkg");if(page==PACKAGE)render();
}
void draw(){
    heading("安装应用");
    block(24,186,432,472,40,WHITE,27);
    label(36,212,408,55,leaf(file),20);
    if(state.empty()){
        label(36,275,408,64,name+"  "+version,27);
        label(36,345,408,42,id,18,SOFT);
        label(36,400,408,42,"SHA256  "+digest.substr(0,16)+"…",-16,SOFT);
        label(36,460,408,42,"应用拥有系统权限，仅安装可信来源",19,0xffcc85);
        pill(67,548,143,65,"取消",backTo);
        pill(234,548,180,65,exists(string(APPS)+"/"+id)?"确认更新":"确认安装",[]{run(true);},BLUE,230);
    }else{
        label(34,343,412,56,state,22);
        if(worker<=0)pill(132,540,217,64,"完成",home);
    }
}
}
