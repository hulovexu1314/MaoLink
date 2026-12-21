package io.maolink.app;

import android.app.AlertDialog;
import android.content.*;
import android.content.res.ColorStateList;
import android.graphics.*;
import android.graphics.drawable.*;
import android.os.Build;
import android.text.*;
import android.util.TypedValue;
import android.view.*;
import android.widget.*;
import org.json.*;
import java.util.*;
import java.util.function.*;
import static android.view.ViewGroup.LayoutParams.*;
import static io.maolink.app.Palette.*;
import static io.maolink.app.Util.*;
import static io.maolink.app.Profile.active;

abstract class Ui {
    final MainActivity a;
    final App app;
    final Palette p;
    final JSONObject state, sub;
    final int status;
    final long revision;
    final Profile profile;
    final LinearLayout frame;
    LinearLayout body;
    ScrollView scroll;
    ListView list;
    private final float density;
    Ui(MainActivity activity) {
        a = activity; app = a.app;
        p = a.palette; state = app.state; sub = active(state); profile = app.profile;
        status=app.status; revision=app.statusRevision;
        density = a.getResources().getDisplayMetrics().density;
        frame = column(); frame.setId(View.generateViewId());
    }
    abstract void build();
    void tick() {}
    void leave() {}
    int offset() { return scroll==null ? 0 : scroll.getScrollY(); }
    void restore(int y) { if (scroll!=null && y>0) scroll.post(() -> scroll.scrollTo(0,y)); }
    int dp(float n) { return Math.round(n*density); }
    int dim(int n) { return n < 0 ? n : dp(n); }
    String t(String s) { return a.t(s); }
    static String value(EditText box) { return box.getText().toString().trim(); }
    static void watch(EditText box, Consumer<String> onChange) {
        box.addTextChangedListener(new TextWatcher() {
            @Override public void beforeTextChanged(CharSequence s,int start,int count,int after) {}
            @Override public void onTextChanged(CharSequence s,int start,int before,int count) {}
            @Override public void afterTextChanged(Editable s) { onChange.accept(s.toString()); }
        });
    }
    LinearLayout column() {
        LinearLayout l = new LinearLayout(a); l.setOrientation(LinearLayout.VERTICAL); return l;
    }
    LinearLayout row() {
        LinearLayout l = new LinearLayout(a);
        l.setOrientation(LinearLayout.HORIZONTAL); l.setGravity(Gravity.CENTER_VERTICAL);
        l.setBaselineAligned(false);
        return l;
    }
    <T extends View> T add(LinearLayout parent,T view,int width,int height,float weight,int left,int top,int right,int bottom) {
        LinearLayout.LayoutParams params = new LinearLayout.LayoutParams(dim(width),dim(height),weight);
        params.setMargins(dp(left),dp(top),dp(right),dp(bottom));
        parent.addView(view,params); return view;
    }
    <T extends View> T add(LinearLayout parent,T view,int w,int h) { return add(parent,view,w,h,0,0,0,0,0); }
    <T extends View> T put(LinearLayout parent,T view,int top) { return add(parent,view,MATCH_PARENT,WRAP_CONTENT,0,0,top,0,0); }
    <T extends View> T fill(LinearLayout parent,T view) { return add(parent,view,0,WRAP_CONTENT,1,0,0,0,0); }
    void pad(View v,int x,int y) { v.setPadding(dp(x),dp(y),dp(x),dp(y)); }
    void space(LinearLayout parent,int n) { add(parent,new Space(a),n,n); }
    void rule(LinearLayout parent,int indent) {
        View line = new View(a); line.setBackgroundColor(p.line);
        LinearLayout.LayoutParams params = new LinearLayout.LayoutParams(MATCH_PARENT,Math.max(1,dp(.65f)));
        params.setMargins(dp(indent),0,0,0); parent.addView(line,params);
    }
    GradientDrawable bg(int color,int radius) {
        GradientDrawable d=new GradientDrawable(); d.setColor(color); d.setCornerRadius(dp(radius)); return d;
    }
    GradientDrawable panel() {
        GradientDrawable d = bg(p.surface,17);
        d.setStroke(Math.max(1,dp(.7f)),p.dark?0x21ffffff:0xeaffffff);
        return d;
    }
    void click(View v, Runnable action) {
        if (action==null) return;
        Drawable saved = v.getBackground();
        v.setBackground(new RippleDrawable(ColorStateList.valueOf(alpha(p.accent,33)),saved,bg(Color.WHITE,12)));
        v.setFocusable(true);
        v.setOnClickListener(k -> {
            try { action.run(); }
            catch (IllegalArgumentException e) { app.toast(message(e)); }
        });
    }
    LinearLayout page() {
        scroll = new ScrollView(a);
        scroll.setFillViewport(false); scroll.setVerticalScrollBarEnabled(false); scroll.setClipToPadding(false);
        scroll.setOverScrollMode(View.OVER_SCROLL_IF_CONTENT_SCROLLS);
        body = column(); body.setPadding(dp(15),dp(1),dp(15),dp(19));
        scroll.addView(body,new ScrollView.LayoutParams(MATCH_PARENT,WRAP_CONTENT));
        add(frame,scroll,MATCH_PARENT,0,1,0,0,0,0);
        return body;
    }
    LinearLayout card(LinearLayout parent,int top,int x,int y) {
        LinearLayout c=column(); c.setBackground(panel()); pad(c,x,y);
        put(parent,c,top); return c;
    }
    LinearLayout card() { return card(body,11,14,5); }
    TextView text(String value,float size,int color,boolean bold) {
        TextView t = new TextView(a);
        t.setText(value); t.setTextSize(TypedValue.COMPLEX_UNIT_SP,size);
        t.setTextColor(color); t.setIncludeFontPadding(false);
        t.setTypeface(Typeface.create(bold?"sans-serif-medium":"sans-serif",Typeface.NORMAL));
        if (bold) t.getPaint().setFakeBoldText(true);
        t.setGravity(Gravity.CENTER_VERTICAL|Gravity.START);
        t.setBreakStrategy(Layout.BREAK_STRATEGY_SIMPLE);
        return t;
    }
    TextView one(String value,float size,int color,boolean bold) {
        TextView v = text(value,size,color,bold);
        v.setSingleLine(); v.setEllipsize(TextUtils.TruncateAt.END); return v;
    }
    TextView center(String s,float size,int color,boolean bold) {
        TextView v=one(s,size,color,bold); v.setGravity(Gravity.CENTER);
        v.setAutoSizeTextTypeUniformWithConfiguration(10,Math.max(11,Math.round(size)),1,TypedValue.COMPLEX_UNIT_SP);
        return v;
    }
    TextView heading(LinearLayout parent,String title) {
        TextView h=text(t(title),16,p.ink,true);
        add(parent,h,MATCH_PARENT,WRAP_CONTENT,0,2,17,0,0); return h;
    }
    TextView hint(LinearLayout parent,String label) {
        TextView v=text(label,12.5f,p.muted,false);
        v.setLineSpacing(dp(3),1f); put(parent,v,7); return v;
    }
    TextView pill(String value,int color) {
        TextView tag=one(value,11.5f,color,true); tag.setGravity(Gravity.CENTER);
        tag.setBackground(bg(alpha(color,p.dark?37:21),20)); pad(tag,10,5); return tag;
    }
    ImageView icon(String name,int size,int color) {
        ImageView image=new ImageView(a);
        int id = a.icon(name);
        if (id!=0) image.setImageResource(id);
        if (!name.equals("brand")) image.setColorFilter(color);
        image.setScaleType(ImageView.ScaleType.FIT_CENTER);
        image.setMinimumWidth(dp(size)); image.setMinimumHeight(dp(size));
        image.setImportantForAccessibility(View.IMPORTANT_FOR_ACCESSIBILITY_NO);
        return image;
    }
    ImageView tile(String name) {
        ImageView icon=icon(name,20,p.accent); pad(icon,8,8); icon.setBackground(bg(p.soft,11)); return icon;
    }
    ImageView flag(String name) {
        Bitmap image=a.flags.forName(name);
        if (image==null) return tile("Earth");
        ImageView view = new ImageView(a); view.setScaleType(ImageView.ScaleType.FIT_CENTER);
        view.setImageBitmap(image); pad(view,6,6); view.setBackground(bg(p.soft,11)); return view;
    }
    ImageView action(String glyph,String label,Runnable event) {
        ImageView v=icon(glyph,20,p.accent); pad(v,10,10);
        v.setContentDescription(t(label)); click(v,event); return v;
    }
    TextView button(String caption,boolean primary,Runnable event) {
        TextView control=center(t(caption),14,primary?p.onAccent:p.accent,true);
        control.setMinHeight(dp(44)); pad(control,10,10);
        control.setBackground(bg(primary?p.solid:p.soft,11)); click(control,event);
        return control;
    }
    LinearLayout actions(LinearLayout parent,int top) {
        LinearLayout r=row(); put(parent,r,top); return r;
    }
    TextView act(LinearLayout r,String caption,boolean primary,Runnable action) {
        if (r.getChildCount()>0) space(r,8);
        return add(r,button(caption,primary,action),0,45,1,0,0,0,0);
    }
    LinearLayout labels(LinearLayout parent,String title,String detail) {
        LinearLayout labels=column(); fill(parent,labels);
        TextView main = text(title,14.5f,p.ink,false);
        main.setMaxLines(2); main.setEllipsize(TextUtils.TruncateAt.END);
        put(labels,main,0);
        if (!detail.isEmpty()) {
            TextView small = text(detail,12,p.muted,false); small.setLineSpacing(dp(1),1);
            small.setMaxLines(3); small.setEllipsize(TextUtils.TruncateAt.END);
            put(labels,small,3);
        }
        return labels;
    }
    LinearLayout item(LinearLayout parent,String glyph,String title,String detail) {
        return dataItem(parent,glyph,t(title),detail);
    }
    LinearLayout dataItem(LinearLayout parent,String glyph,String title,String detail) {
        LinearLayout r=row(); r.setMinimumHeight(dp(61)); pad(r,0,11);
        put(parent,r,0);
        if (!glyph.isEmpty()) { add(r,tile(glyph),36,36); space(r,11); }
        labels(r,title,detail); space(r,6); return r;
    }
    LinearLayout link(LinearLayout parent,String glyph,String title,String detail,Runnable onClick) {
        LinearLayout r=item(parent,glyph,title,detail);
        add(r,icon("ChevronRight",19,p.muted),19,19); click(r,onClick); return r;
    }
    void option(LinearLayout parent,String glyph,String title,String value,Runnable event) {
        LinearLayout r = item(parent,glyph,title,"");
        TextView chosen=one(value,13,p.accent,false); chosen.setMaxWidth(dp(142));
        add(r,chosen,WRAP_CONTENT,WRAP_CONTENT); space(r,3);
        add(r,icon("ChevronDown",18,p.muted),18,18);
        click(r,event);
    }
    void toggle(LinearLayout parent,String glyph,String title,String more,boolean on,Consumer<Boolean> event) {
        LinearLayout r=item(parent,glyph,title,more);
        FrameLayout control = new FrameLayout(a);
        control.setBackground(bg(on?p.solid:p.dark?0xff515976:0xffb6bfd4,14));
        View thumb = new View(a);
        thumb.setBackground(bg(Color.WHITE,11));
        FrameLayout.LayoutParams thumbParams=new FrameLayout.LayoutParams(dp(20),dp(20),
                Gravity.CENTER_VERTICAL|(on?Gravity.END:Gravity.START));
        thumbParams.setMargins(dp(3),0,dp(3),0);
        control.addView(thumb,thumbParams);
        control.setImportantForAccessibility(View.IMPORTANT_FOR_ACCESSIBILITY_NO);
        add(r,control,45,26);
        r.setAccessibilityDelegate(new View.AccessibilityDelegate() {
            @Override public void onInitializeAccessibilityNodeInfo(View view,android.view.accessibility.AccessibilityNodeInfo info) {
                super.onInitializeAccessibilityNodeInfo(view,info);
                info.setClassName(Switch.class.getName()); info.setCheckable(true); info.setChecked(on);
            }
        });
        r.setContentDescription(t(title)+" · "+(on?t("已开启"):t("已关闭"))+(more.isEmpty()?"":" · "+more));
        click(r,() -> event.accept(!on));
    }
    LinearLayout segments(String[] options,int active,IntConsumer event) {
        LinearLayout bar=row(); bar.setBackground(bg(p.dark?0x85111628:0x167083a5,11)); pad(bar,3,3);
        for (int i=0;i<options.length;i++) {
            final int which=i;
            TextView tab=center(t(options[i]),13,i==active?p.onAccent:p.muted,i==active);
            pad(tab,2,2);
            if (i==active) tab.setBackground(bg(p.solid,9));
            tab.setSelected(i==active);
            click(tab,() -> { if (which!=active) event.accept(which); });
            add(bar,tab,0,35,1,0,0,0,0);
        }
        return bar;
    }
    EditText input(LinearLayout parent,String title,String initial,String hint,int lines,boolean secret) {
        if (!title.isEmpty()) put(parent,text(t(title),13,p.muted,false),13);
        EditText e = new EditText(a);
        e.setTextSize(14.5f); e.setTextColor(p.ink); e.setHintTextColor(p.muted);
        e.setHighlightColor(alpha(p.accent,60)); e.setBackground(bg(p.dark?0xff202437:0xffeef1fa,11));
        e.setGravity(Gravity.CENTER_VERTICAL|Gravity.START);
        e.setHint(hint);
        e.setSingleLine(lines<=1);
        e.setInputType(InputType.TYPE_CLASS_TEXT | (lines>1 ? InputType.TYPE_TEXT_FLAG_MULTI_LINE : 0) |
                InputType.TYPE_TEXT_FLAG_NO_SUGGESTIONS | (secret?InputType.TYPE_TEXT_VARIATION_PASSWORD:0));
        e.setImportantForAutofill(View.IMPORTANT_FOR_AUTOFILL_NO);
        e.setSaveEnabled(false);
        if (Build.VERSION.SDK_INT>=26) e.setImeOptions(e.getImeOptions() | android.view.inputmethod.EditorInfo.IME_FLAG_NO_PERSONALIZED_LEARNING);
        if (lines>1) {
            e.setGravity(Gravity.START|Gravity.TOP); e.setMinLines(lines); e.setMaxLines(lines+2);
            e.setVerticalScrollBarEnabled(true);
            e.setOnTouchListener((v,event)->{
                v.getParent().requestDisallowInterceptTouchEvent(v.canScrollVertically(1)||v.canScrollVertically(-1));
                return false;
            });
        }
        e.setText(initial); e.setSelection(initial.length()); e.setMinHeight(dp(46));
        pad(e,12,11); put(parent,e,6); return e;
    }
    EditText number(LinearLayout parent,String label,int initial) {
        EditText field=input(parent,label,String.valueOf(initial),"",1,false);
        field.setInputType(InputType.TYPE_CLASS_NUMBER); return field;
    }
    void menu(String title,String[] names,int current,IntConsumer action) {
        String[] labels=names.clone();
        for (int i=0;i<names.length;i++) labels[i]=t(names[i]);
        AlertDialog.Builder b = builder().setTitle(t(title)).setNegativeButton(t("取消"),null);
        if (current>=0) b.setSingleChoiceItems(labels,current,(d,k)->{d.dismiss(); action.accept(k);});
        else b.setItems(labels,(d,k)->action.accept(k));
        show(b,false);
    }
    AlertDialog.Builder builder() {
        return new AlertDialog.Builder(a,p.dark?android.R.style.Theme_Material_Dialog_Alert:
                android.R.style.Theme_Material_Light_Dialog_Alert);
    }
    AlertDialog show(AlertDialog.Builder source,boolean secure) {
        AlertDialog d=source.create();
        Window w=d.getWindow();
        if (w!=null && secure) w.addFlags(WindowManager.LayoutParams.FLAG_SECURE);
        d.show();
        if (w!=null) {
            w.setBackgroundDrawable(bg(p.white,21));
            int width=a.getResources().getDisplayMetrics().widthPixels;
            w.setLayout(Math.min(width-dp(30),dp(480)),WRAP_CONTENT);
            w.setSoftInputMode(WindowManager.LayoutParams.SOFT_INPUT_ADJUST_RESIZE);
        }
        for (int k : new int[]{-1,-2,-3}) if (d.getButton(k)!=null) d.getButton(k).setTextColor(p.accent);
        return d;
    }
    void info(String title,String message) {
        show(builder().setTitle(t(title)).setMessage(message).setPositiveButton(t("知道了"),null),false);
    }
    void confirm(String title,String message,String ok,Runnable action) {
        show(builder().setTitle(t(title)).setMessage(message).setNegativeButton(t("取消"),null)
                .setPositiveButton(t(ok),(d,k)->action.run()),false);
    }
    AlertDialog form(String title,LinearLayout fields,String ok,boolean secure,App.Job action) {
        ScrollView host=new ScrollView(a); host.addView(fields);
        fields.setPadding(dp(22),dp(2),dp(22),dp(12));
        AlertDialog dialog=show(builder().setTitle(t(title)).setView(host).setNegativeButton(t("取消"),null)
                .setPositiveButton(t(ok),null),secure);
        dialog.getButton(-1).setOnClickListener(v -> {
            try { action.run(); dialog.dismiss(); }
            catch (Exception ex) { app.toast(message(ex)); }
        });
        return dialog;
    }
    void edit(String title,String initial,String hint,String description,Consumer<String> accept) {
        LinearLayout fields=column();
        if (!description.isEmpty()) hint(fields,description);
        EditText field=input(fields,"",initial,hint,1,false);
        form(title,fields,"保存",false,() -> accept.accept(value(field)));
    }
    void off(Runnable action) {
        if (app.status!=App.OFF) app.toast("请先断开连接再修改"); else action.run();
    }
    void empty(String icon,String title,String description,String cta,Runnable action) {
        LinearLayout c=card(body,12,21,28);
        c.setGravity(Gravity.CENTER_HORIZONTAL);
        ImageView image=icon(icon,35,p.accent); image.setBackground(bg(p.soft,18)); pad(image,13,13);
        add(c,image,61,61);
        TextView heading=text(t(title),18,p.ink,true); heading.setGravity(Gravity.CENTER);
        put(c,heading,15);
        TextView subtitle=hint(c,description); subtitle.setGravity(Gravity.CENTER);
        if (!cta.isEmpty()) add(c,button(cta,true,action),MATCH_PARENT,47,0,20,19,20,0);
    }
    ListView list(BaseAdapter adapter) {
        list=new ListView(a); list.setDivider(null); list.setClipToPadding(false);
        list.setPadding(dp(15),dp(6),dp(15),dp(16)); list.setSelector(new ColorDrawable(Color.TRANSPARENT));
        list.setVerticalScrollBarEnabled(false); list.setAdapter(adapter);
        add(frame,list,MATCH_PARENT,0,1,0,0,0,0);
        return list;
    }
}
