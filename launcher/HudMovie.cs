using System;
using System.IO;
using System.Text;

namespace EidolonVR {
// Edit one SHA-verified GFX movie. Every input position is in stock coordinates.
// Only output lengths depend on the generated artwork.
internal sealed partial class HudMovie {
    readonly byte[] source;
    readonly MemoryStream output=new MemoryStream();
    readonly BinaryWriter writer;
    int cursor;
    HudMovie(byte[] data){source=data;writer=new BinaryWriter(output);}
    static void Check(bool ok){if(!ok)throw new InvalidDataException("Unexpected HUD layout");}
    int Position {get{return checked((int)output.Position);}}
    void CopyTo(int end){
        Check(cursor<=end && end<=source.Length);
        writer.Write(source,cursor,end-cursor);cursor=end;
    }
    void emit(int value){writer.Write(checked((byte)value));}
    void Bytes(params byte[] data){writer.Write(data);}
    void U30(int value){
        Check(value>=0 && value<16384);
        if(value>=128){emit((value&127)|128);value>>=7;}
        emit(value);
    }
    void Replace(int at,int expected,int value){
        CopyTo(at);Check(source[cursor++]==expected);emit(value);
    }
    void Tag(int type,int length){
        writer.Write((ushort)((type<<6)|63));writer.Write(length);
    }
    void EndTag(int start){
        int end=Position;
        output.Position=start+2;writer.Write(end-start-6);output.Position=end;
    }
    void Field(int offset,int extent,int height,int size,int left,int top,int bottom){
        int rect=offset+2,width=source[rect]>>3;
        Check(width>=10 && width<=16 && height==rect+(5+4*width+7)/8+4 &&
              BitConverter.ToUInt16(source,height)==360);
        int[] bounds={left,25000,top,bottom};
        for(int axis=0;axis<4;axis++){
            if(axis==1 && offset!=27679)continue;
            int value=bounds[axis],limit=1<<(width-1);
            Check(value>=-limit && value<limit);
            for(int bit=0;bit<width;bit++){
                int k=5+axis*width+bit,mask=128>>(k&7),idx=rect+k/8;
                source[idx]=(byte)((source[idx]&~mask)|(((value>>(width-bit-1))&1)!=0?mask:0));
            }
        }
        BitConverter.GetBytes((ushort)(size*20)).CopyTo(source,height);
        string html=Encoding.ASCII.GetString(source,offset,extent);
        for(int i=html.IndexOf("size=\"18\"",StringComparison.Ordinal);i>=0;
            i=html.IndexOf("size=\"18\"",i+9,StringComparison.Ordinal)){
            source[offset+i+6]=(byte)('0'+size/10);source[offset+i+7]=(byte)('0'+size%10);
        }
    }
    void Shadow(int at){
        CopyTo(at);Check(source[at]==191 && source[at+1]==6 && BitConverter.ToInt32(source,at+2)==18);
        Tag(70,44);cursor+=6;emit(source[cursor++]);emit(1);CopyTo(at+24);
        Bytes(1,0);writer.Write(0x98000000u);
        writer.Write(98304);writer.Write(98304);writer.Write(102944);writer.Write(49152);
        Bytes(0,1,0x21);
    }
    // Keep frame one and the original symbol linkage. Each extra frame
    // replaces just the drawing at its authored depth with an identity matrix.
    void Frames(int at,int symbol,int depth,params int[] shapes){
        CopyTo(at);int start=Position;
        int end=at+6+BitConverter.ToInt32(source,at+2);
        Check(source[at]==255 && source[at+1]==9 && source[at+6]==symbol &&
              source[at+8]==1 && BitConverter.ToInt32(source,end-4)==64);
        Replace(at+8,1,1+shapes.Length);CopyTo(end-2);
        if(symbol==4)Bytes(0x02,7,3,0); // remove second part of the authored Tab hint
        foreach(int id in shapes){
            Bytes(0x86,6,7);writer.Write((ushort)depth);writer.Write((ushort)id);
            Bytes(0,64,0);
        }
        CopyTo(end);EndTag(start);
    }
    void Count(int at,int expected,int added){
        CopyTo(at);
        int n=source[cursor++];
        if(n>=128)n=(n&127)|(source[cursor++]<<7);
        Check(n==expected);U30(n+added);
    }

    // AVM2 indexes in this movie. Two public class fields keep the choice
    // for clips created after Play. Frame 1 is always authored.
    const int Main=55,Pickup=60,Start=97,Go=139,Alias=205,FieldFrame=209,BagFrame=210,Wake=211;
    static readonly string[] Names={"startGamX","startGam4","startGam5","startGamS","fieldFrame","bagFrame","wakeGlyph"};
    void Slot(int name,int type){U30(name);Bytes(0,0);U30(type);emit(0);}
    void SetFrame(int slot,int frame){
        Bytes(0x60,Main,0x24);emit(frame);prop(0x61,slot);
    }
    void Select(int child,int slot){
        emit(0xd0);if(child!=0)get(child);
        if(slot==0)Bytes(0x24,1);
        else{Bytes(0x60,Main);get(slot);}
        prop(0x4f,Go);emit(1);
    }
    void Constructor(int at,int slot){
        // Original constructor only calls super(). Stop on the requested frame.
        Replace(at+1,1,2);Replace(at+5,6,16);CopyTo(at+11);Select(0,slot);
    }
    void Script(){
        CopyTo(82938);int start=Position;
        Count(83073,250,Names.Length);CopyTo(88766);
        foreach(string name in Names){U30(name.Length);writer.Write(Encoding.ASCII.GetBytes(name));}
        Count(89065,205,Names.Length);CopyTo(89740);
        for(int i=0;i<Names.Length;i++){Bytes(7,1);U30(250+i);}
        Count(89740,151,4);CopyTo(90373);
        for(int i=0;i<4;i++)Bytes(0,4,0,0);
        Count(90534,9,1);CopyTo(90574);Slot(Wake,10);
        Count(90660,51,4);CopyTo(90882);
        for(int i=0;i<4;i++){U30(Alias+i);Bytes(1,0);U30(151+i);}
        Count(91041,0,2);Slot(FieldFrame,3);Slot(BagFrame,3);
        Count(91246,151,4);
        Constructor(91558,FieldFrame);Constructor(92055,BagFrame);
        // Original switch exits target this return. Insert centering there.
        Replace(92575,3,6);Replace(92576,2,4);Count(92579,745,141);
        CopyTo(93325);int tail=Position;CenterPassage();Check(Position-tail==141);
        Replace(93333,20,33);CopyTo(93353);Select(Wake,FieldFrame); // eyelids frame 38
        Replace(96705,76,99);CopyTo(96781);
        SetFrame(FieldFrame,1);SetFrame(BagFrame,1);Select(Pickup,0);
        CopyTo(98412);
        for(int i=0;i<4;i++){
            U30(151+i);Bytes(2,1,10,11,33);int code=Position;
            Bytes(0xd0,0x30,0xd0,0x4f,Start,0); // stock startGame()
            SetFrame(FieldFrame,i==0?2:3);SetFrame(BagFrame,2+i);
            Select(Pickup,FieldFrame);emit(0x47);
            Check(Position-code==33);Bytes(0,0);
        }
        EndTag(start);
    }
    internal static byte[] Build(byte[] verifiedMovie){
        Check(verifiedMovie.Length==98814 && BitConverter.ToInt32(verifiedMovie,4)==98814);
        return new HudMovie(verifiedMovie).Build();
    }
    byte[] Build(){
        Field(16946,194,16961,30,-3900,-154,778);
        Field(27679,573,27694,30,0,-40,5900);
        Field(82706,53,82721,36,-5700,-225,910);
        CopyTo(16005);Shapes();
        Frames(16005,4,1,119,120,121,122); // View, SHARE, Create, Triangle
        Frames(16465,8,2,123,124); // RT, R2
        Replace(17160,32,58);Shadow(17168);
        Frames(28462,89,2,117,118); // pickup and wake share X and Square
        int eyes=Position;
        Replace(29389,141,151);Replace(29391,22,54);CopyTo(29404);
        writer.Write(Encoding.ASCII.GetBytes("wakeGlyph\0"));
        CopyTo(71215);EndTag(eyes);
        Shadow(82777);Script();CopyTo(source.Length);
        byte[] result=output.ToArray();BitConverter.GetBytes(result.Length).CopyTo(result,4);
        return result;
    }
}
}
