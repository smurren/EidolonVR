using System;
using System.IO;
namespace EidolonVR {
// Restricted to the original supported Startup package and its three verified blocks.
internal sealed class HudPackage {
 internal const string PathName="UDKGame/CookedPC/Startup.upk";
 internal const string Installed="8DB7C25DE5675161CDB8109D69A741CB13122DE18A8FB4549D01D5908F877207";
 byte[] src,b;
 int D(byte[] a,int i){return BitConverter.ToInt32(a,i);}
 int I(int i){return D(b,i);}
 // The pinned source uses LZO blocks. Bound each token to its own input
 // and output span, including overlapping back-references.
 int input, end, output, limit;
 int Next(){
    Require(input<end);
    return src[input++];
 }
 int Extended(int mask){
    int n=mask,value;
    while((value=Next())==0)n=checked(n+255);
    return checked(n+value);
 }
 void Literals(int n){
    Require(n>=0 && n<=end-input && n<=limit-output);
    Buffer.BlockCopy(src,input,b,output,n);
    input+=n;output+=n;
 }
 void Chunk(int start,int size,int dest,int length){
    input=start;end=checked(start+size);output=dest;limit=checked(dest+length);
    Require(start>=0 && end<=src.Length && dest>=0 && limit<=b.Length);
    if(length==size){Literals(size);return;}
    int t=Next(),state=0;
    if(t>17){
        Literals(t-17);state=Math.Min(4,t-17);t=Next();
    }
    while(true){
        int distance,n;
        if(t<16 && state==0){
            Literals(checked((t==0?Extended(15):t)+3));
            state=4;t=Next();continue;
        }
        if(t>=64){
            distance=1+((t>>2)&7)+(Next()<<3);n=1+(t>>5);
        }else if(t>=16){
            int mask=t>=32?31:7;
            n=t&mask;
            if(n==0)n=Extended(mask);
            n=checked(n+2);
            distance=(Next()|(Next()<<8))>>2;
            if(t>=32)distance++;
            else{
                distance+=(t&8)<<11;
                if(distance==0)break;
                distance+=16384;
            }
        }else{
            distance=1+(t>>2)+(Next()<<2)+(state==4?2048:0);
            n=state==4?3:2;
        }
        Require(distance<=output-dest && n<=limit-output);
        for(int j=0;j<n;j++){b[output]=b[output-distance];output++;}
        state=src[input-2]&3;
        Literals(state);t=Next();
    }
    Require(input==end && output==limit);
 }
 // Only the pinned startup image. No general package writer or compressor.
 const int header=117, count=143, tableEnd=header+16*count, disk=5965, block=131072;
 const int logicalEnd=133820540, raw=104032716, serial=2700885+32;
 static void Require(bool ok){if(!ok)throw new InvalidDataException("startup layout");}
 static void Set(byte[] data,int offset,int value){BitConverter.GetBytes(value).CopyTo(data,offset);}
 static string Hash(byte[] data,int pos,int n){
    using(var sha=System.Security.Cryptography.SHA256.Create())
        return BitConverter.ToString(sha.ComputeHash(data,pos,n)).Replace("-","");
 }
 static void DirectoryCheck(byte[] data,int chunks,int logicalSize){
    Require(BitConverter.ToUInt32(data,0)==0x9e2a83c1 && BitConverter.ToInt32(data,109)==2 &&
        BitConverter.ToInt32(data,113)==chunks);
    int physical=3677+16*chunks,logical=3677;
    checked {
        for(int i=0;i<chunks;i++){
            int row=header+16*i;
            int rawSize=BitConverter.ToInt32(data,row+4),size=BitConverter.ToInt32(data,row+12);
            Require(BitConverter.ToInt32(data,row)==logical && BitConverter.ToInt32(data,row+8)==physical &&
                size>=24 && physical+size<=data.Length && rawSize>0);
            int blocks=(rawSize+block-1)/block;
            Require(BitConverter.ToUInt32(data,physical)==0x9e2a83c1 &&
                BitConverter.ToInt32(data,physical+4)==block && BitConverter.ToInt32(data,physical+12)==rawSize &&
                BitConverter.ToInt32(data,physical+8)==size-16-8*blocks);
            int total=16+8*blocks;
            for(int k=0;k<blocks;k++){
                int p=physical+16+8*k,n=BitConverter.ToInt32(data,p);
                Require(n>0 && BitConverter.ToInt32(data,p+4)==Math.Min(block,rawSize-k*block));
                total+=n;
            }
            Require(total==size);physical+=size;logical+=rawSize;
        }
    }
    Require(physical==data.Length && logical==logicalSize);
 }
 int ReadBlock(int row,int id,int dest){
    int baseOffset=D(src,row+8);
    int blocks=(D(src,baseOffset+12)+block-1)/block;
    Require(D(src,baseOffset+4)==block && id<blocks);
    int p=baseOffset+16+blocks*8;
    for(int k=0;k<id;k++)p+=D(src,baseOffset+16+k*8);
    Require(dest>=0 && D(src,baseOffset+20+id*8)<=b.Length-dest);
    Chunk(p,D(src,baseOffset+16+id*8),dest,D(src,baseOffset+20+id*8));
    return p;
 }
 // Single literal run and end marker for the two new LZO blocks.
 static byte[] Literal(byte[] data){
    using(var m=new MemoryStream()){
        m.WriteByte(0);
        int n=data.Length-18;
        while(n>255){m.WriteByte(0);n-=255;}
        m.WriteByte((byte)n);m.Write(data,0,data.Length);
        m.WriteByte(17);m.WriteByte(0);m.WriteByte(0);
        return m.ToArray();
    }
 }
 internal byte[] Build(byte[] stock){
    src=stock;
    Require(src.Length==108921307&&Hash(src,0,src.Length)=="4053A22CBEAF22842D909CE739EB79B1060BD2540037EFA09C8CB047E9FCDD79");
    DirectoryCheck(src,count,logicalEnd);
    Require(D(src,113)==count&&D(src,125)==disk&&D(src,117)==3677);
    b=new byte[2*block];
    ReadBlock(1989,3,0);ReadBlock(1989,4,block);
    int start=raw-(D(src,1989)+3*block);
    Require(I(start+237)==98818&&I(start+245)==98814&&Hash(b,start+249,98814)=="0340C570A4DBB857454936BD7EADE22F59167312A992D9B22E9E6DDC06FE9D6A");
    byte[] original=new byte[98814];
    Buffer.BlockCopy(b,start+249,original,0,original.Length);
    byte[] movie=HudMovie.Build(original);
    Require(movie.Length<=block-257 && D(movie,4)==movie.Length);
    byte[] obj=new byte[checked(257+movie.Length)];
    Buffer.BlockCopy(b,start,obj,0,249);
    Buffer.BlockCopy(movie,0,obj,249,movie.Length);
    Buffer.BlockCopy(b,start+249+98814,obj,obj.Length-8,8);
    Set(obj,237,movie.Length+4);Set(obj,245,movie.Length);
    byte[] tail=Literal(obj);
    b=new byte[block];
    int oldPos=ReadBlock(header,20,0), entry=serial-(3677+20*block);
    Require(I(entry)==99071&&I(entry+4)==raw);
    Set(b,entry,obj.Length);Set(b,entry+4,logicalEnd);
    byte[] changed=Literal(b);
    int record=disk+16+20*8, oldLen=D(src,record), delta=changed.Length-oldLen;
    int last=checked(src.Length+delta+16);
    byte[] result=new byte[checked(last+24+tail.Length)];
    // Preserve every other compressed block, logical address and object number.
    Buffer.BlockCopy(src,0,result,0,tableEnd);
    Buffer.BlockCopy(src,tableEnd,result,tableEnd+16,oldPos-tableEnd);
    Buffer.BlockCopy(changed,0,result,oldPos+16,changed.Length);
    Buffer.BlockCopy(src,oldPos+oldLen,result,oldPos+16+changed.Length,src.Length-oldPos-oldLen);
    Set(result,113,count+1);
    for(int i=header;i<tableEnd;i+=16)Set(result,i+8,D(src,i+8)+16+(i==header?0:delta));
    Set(result,129,D(src,129)+delta);
    Set(result,disk+16+8,D(src,disk+8)+delta);Set(result,record+16,changed.Length);
    int p=tableEnd;
    foreach(int x in new[]{logicalEnd,obj.Length,last,tail.Length+24}){Set(result,p,x);p+=4;}
    p=last;
    foreach(int x in new[]{D(src,0),block,tail.Length,obj.Length,tail.Length,obj.Length}){Set(result,p,x);p+=4;}
    Buffer.BlockCopy(tail,0,result,p,tail.Length);
    DirectoryCheck(result,count+1,logicalEnd+obj.Length);
    return result;
 }
}




internal sealed partial class Install {
    // BY_HANDLE_FILE_INFORMATION through nNumberOfLinks and file index.
    [System.Runtime.InteropServices.DllImport("kernel32.dll",SetLastError=true)]
    static extern bool GetFileInformationByHandle(Microsoft.Win32.SafeHandles.SafeFileHandle handle,
        [System.Runtime.InteropServices.Out] [System.Runtime.InteropServices.MarshalAs(
            System.Runtime.InteropServices.UnmanagedType.LPArray,SizeConst=13)] uint[] fields);
    static void PrivatePackage(string path){
        Plain(path);
        if(!File.Exists(path))return;
        using(var input=File.OpenRead(path)){
            uint[] info=new uint[13];
            if(!GetFileInformationByHandle(input.SafeFileHandle,info)||info[10]!=1)
                throw new IOException("A private startup package must have a single file link.");
        }
    }
    internal static void EnsureHud(string target,string source,Action<string> status){
        PrivatePackage(target);
        if(File.Exists(target) && new FileInfo(target).Length==109126831 && Hash(target)==HudPackage.Installed)return;
        if(source==null)throw new SourceRequired();
        string path=Path.Combine(source,HudPackage.PathName);
        Plain(path);
        if(String.Equals(Path.GetFullPath(target),Path.GetFullPath(path),Ignore)||
           !File.Exists(path)||new FileInfo(path).Length!=108921307)
            throw new Problem("Unsupported startup package","Verify the original Steam files for build 489887.");
        status("Preparing the VR interface...");
        byte[] data;
        try{data=new HudPackage().Build(File.ReadAllBytes(path));}
        catch(InvalidDataException){throw new Problem("Unsupported startup package","Verify the original Steam files for build 489887.");}
        Directory.CreateDirectory(Path.GetDirectoryName(target));
        string temp=target+"."+Guid.NewGuid().ToString("N");
        using(var f=new FileStream(temp,FileMode.CreateNew,FileAccess.Write,FileShare.None)){
            f.Write(data,0,data.Length);f.Flush(true);
        }
        PrivatePackage(temp);
        if(Hash(temp)!=HudPackage.Installed)throw new IOException("VR interface verification failed.");
        PrivatePackage(target);
        if(File.Exists(target))File.Replace(temp,target,null);
        else File.Move(temp,target);
    }
}
}

