using System;
using System.IO;

namespace EidolonVR {
internal sealed partial class HudMovie {
    // Original vector drawings in stage units, independent of controller bindings.
    enum Sign { faceWest,square,view,shareLabel,create,triangle,rightTrigger,r2 }
    void Shapes(){
        int id=117;
        foreach(Sign sign in Enum.GetValues(typeof(Sign))){
            byte[] payload=new Stroke().Draw(id++,sign);
            Tag(32,payload.Length);
            writer.Write(payload);
        }
    }
    sealed class Stroke {
        byte[] data=new byte[160];
        int bit=0,x=0,y=0;
        bool valid=true;
        void put(int n,int v){
            if(n<=0||n>24||bit+n>data.Length*8){valid=false;return;}
            for(int s=n-1;s>=0;s--,bit++)data[bit/8]|=(byte)(((v>>s)&1)<<(7-bit%8));
        }
        void octet(int v){put(8,v);}
        void word(int v){octet(v);octet(v>>8);}
        void align(){bit=(bit+7)&~7;}
        void move(int a,int b){
            put(6,9);put(5,12);put(12,a);put(12,b);put(1,1);x=a;y=b;
        }
        void line(int a,int b){
            int dx=a-x,dy=b-y;
            put(2,3);put(4,9); // 11 bits
            if(dx!=0&&dy!=0){put(1,1);put(11,dx);put(11,dy);}
            else{put(1,0);put(1,dy!=0?1:0);put(11,dy!=0?dy:dx);}
            x=a;y=b;
        }
        void curve(int cx,int cy,int a,int b){
            put(2,2);put(4,6);
            foreach(int t in new[]{cx-x,cy-y,a-cx,b-cy}){if(t<-128||t>127)valid=false;put(8,t);}
            x=a;y=b;
        }
        // Compact straight segments for the small five-letter label. SWF
        // signed nine-bit deltas cover each segment in this artwork.
        void letterLine(int a,int b){
            int dx=a-x,dy=b-y;
            if(dx<-256||dx>255||dy<-256||dy>255){valid=false;return;}
            put(2,3);put(4,7);
            if(dx!=0&&dy!=0){put(1,1);put(9,dx);put(9,dy);}
            else{put(1,0);put(1,dy!=0?1:0);put(9,dy!=0?dy:dx);}
            x=a;y=b;
        }
        public byte[] Draw(int id,Sign symbol){
            word(id);put(5,12);
            if(symbol==Sign.faceWest||symbol==Sign.square){foreach(int n in new[]{-65,467,0,550})put(12,n);}
            else if(symbol==Sign.triangle||symbol==Sign.view||symbol==Sign.create||symbol==Sign.shareLabel){foreach(int n in new[]{-142,1070,-566,90})put(12,n);}
            else if(symbol==Sign.rightTrigger||symbol==Sign.r2){foreach(int n in new[]{-99,554,-4,536})put(12,n);}
            else throw new InvalidDataException("Unknown drawing");
            align();octet(0);octet(1);word(38);
            foreach(int n in new[]{255,255,255,244})octet(n);
            octet(1);
            if(symbol==Sign.square){
                move(26,100);line(376,100);line(376,450);line(26,450);line(26,100);
            }else if(symbol==Sign.triangle){
                // Center a closed triangle in the original backpack symbol bounds.
                move(464,-500);line(765,22);line(163,22);line(464,-500);
            }else if(symbol==Sign.shareLabel){
                // Original single-stroke uppercase lettering inside the TabTut bounds.
                move(141,-342);letterLine(-7,-342);letterLine(-7,-230);letterLine(141,-230);letterLine(141,-118);letterLine(-7,-118);
                move(218,-342);letterLine(218,-118);
                move(365,-342);letterLine(365,-118);
                move(218,-230);letterLine(365,-230);
                move(442,-118);letterLine(515,-342);letterLine(589,-118);
                move(478,-230);letterLine(552,-230);
                move(666,-118);letterLine(666,-342);letterLine(811,-342);letterLine(811,-230);letterLine(666,-230);letterLine(811,-118);
                move(1032,-342);letterLine(884,-342);letterLine(884,-118);letterLine(1032,-118);
                move(884,-230);letterLine(1008,-230);
            }else if(symbol==Sign.create){
                move(114,-239);line(796,-239);line(796,48);line(114,48);line(114,-239);
                move(455,-333);line(455,-538);move(224,-325);line(59,-490);move(686,-325);line(851,-490);
            }else if(symbol==Sign.faceWest){
                move(201,19);
                curve(298,19,369,94);curve(438,169,438,274);
                curve(438,379,369,454);curve(298,529,201,529);
                curve(104,529,33,454);curve(-36,379,-36,274);
                curve(-36,169,33,94);curve(104,19,201,19);
                move(106,164);line(296,384);move(296,164);line(106,384);
            }else if(symbol==Sign.rightTrigger||symbol==Sign.r2){
                move(-67,495);line(-67,162);curve(-67,45,43,45);
                line(399,45);curve(510,45,510,162);line(510,495);line(-67,495);
                move(45,390);line(45,159);line(127,159);
                curve(198,159,198,219);curve(198,275,127,275);
                line(45,275);move(112,275);line(204,390);
                if(symbol==Sign.r2){
                    move(253,211);curve(260,149,338,149);curve(425,149,410,221);
                    line(256,388);line(423,388);
                }else{move(249,159);line(416,159);move(332,159);line(332,390);}
            }else{
                move(194,-61);line(-93,-61);line(-93,-527);line(558,-527);line(558,-388);
                move(210,-350);line(875,-350);line(875,60);line(210,60);line(210,-350);
            }
            put(6,0);align();if(!valid)throw new InvalidDataException("Shape overflow");
            Array.Resize(ref data,bit/8);return data;
        }
    }

    void number(int n){
        emit(0x25);emit((n&127)|128);emit(n>>7);
    }
    void prop(int op,int name){
        emit(op);emit((name&127)|(name>=128?128:0));if(name>=128)emit(name>>7);
    }
    void get(int name){prop(0x66,name);}
    void line(int j,int name){
        emit(0xd2);emit(0x24);emit(j);prop(0x46,187);emit(1);get(name);
    }
    void origin(int axis,int middle){
        emit(0xd2);number(middle);
        emit(0xd0);get(axis);emit(0xa1);
        emit(0xd0);get(38);get(axis);emit(0xa1);
    }
    void CenterPassage(){
        // AVM2 local 2 = this.whitman.txt. Local 3 = widest measured line.
        emit(0xd0);get(38);get(145);emit(0xd6);
        line(0,186);emit(0xd7);
        for(int i=1;i<4;++i){
            line(i,186);emit(0x2a);emit(0xd3);
            emit(0x16);emit(5);emit(0);emit(0); // ifle: pop narrower candidate
            emit(0xd7);emit(0x10);emit(1);emit(0);emit(0);
            emit(0x29);
        }
        // Convert from stage to the parent. Allow for the 2 unit text gutter.
        origin(161,960-2);emit(0xd3);emit(0x24);emit(2);emit(0xa3);emit(0xa1);prop(0x61,161);
        // getLineMetrics.height excludes the field's authored eight units of
        // leading. Four lines add three such gaps to the whole block.
        origin(160,540-2-3*8/2);line(0,189);emit(0x24);emit(2);emit(0xa2);emit(0xa1);prop(0x61,160);
    }
}
}
