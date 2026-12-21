package io.maolink.app;

import android.content.Context;
import android.content.res.Configuration;
import android.graphics.*;
import android.view.View;
import android.widget.FrameLayout;
import android.widget.ImageView;
import android.util.LruCache;
import java.util.*;
import java.util.regex.*;
import org.json.JSONObject;
import static io.maolink.app.Util.*;

final class Palette {
    static final String[] ACCENTS = {"#6555ed","#0074ff","#e11d48","#db2777","#9333ea","#4f46e5",
            "#2563eb","#0891b2","#059669","#16a34a","#ea580c","#dc2626","#525252","#facc15"};
    static final String[] COLORS = {"默认紫","经典蓝","玫红","粉红","紫色","靛蓝","蓝色","青色","翡翠绿","绿色","橙色","红色","中性灰","黄色"};
    final int ink, muted, line, accent, solid, onAccent, blue, surface, soft, base, glow, green, good, red, faint, white;
    final boolean dark, glass, light;
    Palette(Context context, JSONObject state) {
        dark = night(context,state);
        glass = state.optBoolean("glass",true);
        light = state.optBoolean("lightweight");
        int hue = Color.parseColor(ACCENTS[Math.max(0,Math.min(13,state.optInt("accent")))]);
        ink = dark ? 0xfff3f4ff : 0xff20263d;
        muted = dark ? 0xffb0bdd9 : 0xff606e8c;
        line = dark ? 0x245f78b8 : 0x217583af;
        solid = Color.luminance(hue)>0.57 ? blend(hue,0xff302100,.36f) : hue;
        onAccent = Color.luminance(solid)>.34 ? 0xff17213b : Color.WHITE;
        accent = dark ? blend(hue,0xffe5e4ff,.49f) : blend(solid,0xff10143a,.07f);
        blue = dark ? 0xff292e49 : 0xffe8ebff;
        surface = dark ? (glass?0xe0262b40:0xff25293b) : (glass?0xcaffffff:0xffffffff);
        base = dark ? 0xff171a27 : 0xfff3f5fb;
        soft = dark ? blend(0xff282c40,hue,.18f) : blend(0xfff9f9ff,hue,.08f);
        faint = dark ? 0x6d161c2e : 0x937789ac;
        glow = dark ? 0xff383e62 : 0xffe0e5ff;
        green = dark ? 0xff44dac0 : 0xff00ae8d;
        good = dark ? 0xff5de3bf : 0xff00765a;
        red = dark ? 0xffff939a : 0xffc63851;
        white = dark ? 0xff30344c : 0xffffffff;
    }
    static boolean night(Context c,JSONObject state) {
        String mode = state.optString("theme","system");
        if (mode.equals("auto")) {
            Calendar cal = Calendar.getInstance();
            int t = cal.get(Calendar.HOUR_OF_DAY)*60+cal.get(Calendar.MINUTE);
            int from=state.optInt("day",420),to=state.optInt("night",1140);
            return from<to ? t<from || t>=to : t>=to && t<from;
        }
        if (mode.equals("system"))
            return (c.getResources().getConfiguration().uiMode & Configuration.UI_MODE_NIGHT_MASK) == Configuration.UI_MODE_NIGHT_YES;
        return mode.equals("night");
    }
    static int blend(int a,int b,float t) {
        return Color.rgb(Math.round(Color.red(a)*(1-t)+Color.red(b)*t),
                Math.round(Color.green(a)*(1-t)+Color.green(b)*t),
                Math.round(Color.blue(a)*(1-t)+Color.blue(b)*t));
    }
    static int alpha(int c,int a) { return (c & 0xffffff) | (a << 24); }
    FrameLayout background(Context context) {
        return new FrameLayout(context) {
            final Paint paint = new Paint(Paint.ANTI_ALIAS_FLAG);
            final Path wave = new Path();
            { setWillNotDraw(false); }
            @Override protected void onDraw(Canvas c) {
                float w=getWidth(),h=getHeight();
                c.drawColor(base);
                if (!glass || light || w<=0 || h<=0) return;
                paint.setStyle(Paint.Style.FILL);
                paint.setShader(new LinearGradient(0,0,w,h,new int[]{blue,dark?0xff171c30:0xffe7eaff,
                        dark?0xff1e2237:0xfff1efff,dark?0xff152439:0xffdfefff},null,Shader.TileMode.CLAMP));
                c.drawRect(0,0,w,h,paint);
                bloom(c,w*.95f,h*.08f,w*.8f,dark?0x644266a8:0xb086cefc);
                bloom(c,w*.14f,h*.67f,w*.94f,alpha(solid,dark?42:39));
                wave.reset(); wave.moveTo(-w*.1f,h*.68f);
                wave.cubicTo(w*.3f,h*.45f,w*.72f,h*.73f,w*1.1f,h*.23f);
                wave.lineTo(w*1.1f,h*.43f);
                wave.cubicTo(w*.72f,h*.8f,w*.6f,h*.51f,-w*.1f,h*.93f);
                wave.close();
                paint.setShader(new LinearGradient(0,h*.4f,w,h*.84f,alpha(Color.WHITE,dark?15:90),0x00ffffff,Shader.TileMode.CLAMP));
                c.drawPath(wave,paint);
                paint.setShader(null); paint.setColor(alpha(Color.WHITE,dark?25:140));
                paint.setStrokeWidth(getResources().getDisplayMetrics().density*.65f); paint.setStyle(Paint.Style.STROKE);
                c.drawPath(wave,paint);
            }
            void bloom(Canvas c,float x,float y,float r,int color) {
                paint.setShader(new RadialGradient(x,y,r,color,alpha(color,0),Shader.TileMode.CLAMP));
                c.drawCircle(x,y,r,paint);
            }
        };
    }
    static final class Flags {
        private final Map<String,Integer> regions = new HashMap<>();
        private final LruCache<String,Integer> cache = new LruCache<>(480);
        private final Map<Integer,Bitmap> cells = new HashMap<>();
        private Bitmap sheet;
        private Pattern places;
        Flags(Context context) {
            try {
                sheet = BitmapFactory.decodeStream(context.getAssets().open("flags.png"));
                String[] rows = str(asset(context,"flags.tsv")).trim().split("\\r?\\n");
                for (int i=0;i<rows.length;i++)
                    for (String s : rows[i].split("\\t")) regions.put(normalize(s),i);
                List<String> labels = new ArrayList<>(regions.keySet());
                labels.sort((a,b)->Integer.compare(b.length(),a.length()));
                StringBuilder regex = new StringBuilder();
                for (String label : labels) {
                    if (regex.length()!=0) regex.append('|');
                    if (label.charAt(0)>'Z') regex.append(Pattern.quote(label));
                    else regex.append("(?<![A-Z])").append(Pattern.quote(label)).append("(?![A-Z])");
                }
                places = Pattern.compile(regex.toString());
            } catch (Exception ignored) {}
        }
        private static String normalize(String name) {
            return Profile.normalized(name).replaceAll("[\\s._–—-]+"," ");
        }
        Bitmap forName(String name) {
            if (places==null || sheet==null || name.isEmpty()) return null;
            Integer index = cache.get(name);
            if (index==null) {
                String n = normalize(name);
                index=-1;
                for (int p=0;p+4<=n.length();p++) {
                    int a=n.codePointAt(p)-0x1f1e6, b=n.codePointAt(p+2)-0x1f1e6;
                    if (a>=0 && a<26 && b>=0 && b<26) {
                        index = regions.getOrDefault(""+(char)(65+a)+(char)(65+b),-1); break;
                    }
                }
                if (index<0) {
                    Matcher m = places.matcher(n);
                    if (m.find()) index=regions.getOrDefault(m.group(),-1);
                }
                cache.put(name,index);
            }
            if (index<0 || index/16*54+54>sheet.getHeight()) return null;
            if (!cells.containsKey(index)) {
                Bitmap flag = Bitmap.createBitmap(72,54,Bitmap.Config.ARGB_8888);
                Canvas canvas = new Canvas(flag);
                Path path = new Path(); path.addRoundRect(0,0,72,54,9,9,Path.Direction.CW);
                canvas.clipPath(path);
                canvas.drawBitmap(sheet,-index%16*72,-(index/16)*54,null);
                cells.put(index,flag);
            }
            return cells.get(index);
        }
    }
}
