package io.maolink.app;

import android.graphics.Bitmap;
import android.graphics.drawable.GradientDrawable;
import android.view.*;
import android.widget.*;
import java.util.*;
import java.util.function.Consumer;
import org.json.JSONObject;
import static android.view.ViewGroup.LayoutParams.*;
import static io.maolink.app.Util.*;

final class Nodes extends Ui {
    private final String[] ordering={"原始顺序","延迟优先","名称顺序","稳定优先"};
    private final String[] levels={"稳健","均衡","灵敏"};
    private final List<String> choices=new ArrayList<>();
    private final Map<String,String> folded=new HashMap<>();
    private String group, current;
    private boolean auto;
    private TextView batch, summary;
    private final Set<String> excluded;
    private final Adapter adapter=new Adapter();
    private int last;
    Nodes(MainActivity a) {
        super(a);
        excluded=profile==null?Collections.emptySet():profile.excluded(sub);
    }
    @Override void build() {
        if (profile==null) {
            page();
            JSONObject account=Subscriptions.accountWithoutProfile(state);
            if (account==null) {
                empty("Network","暂无可用节点","导入订阅后，就能选择节点、测速和设置过滤词。","添加订阅",()->a.tab(MainActivity.SUBS));
            } else if (app.subs.pending.equals(account.optString("id"))) {
                empty("RefreshCcw","正在同步节点","正在获取并校验猫猫云账号配置。","查看账号",()->a.showAccount(account));
            } else {
                String issue=account.optString("profileIssue");
                empty("Cat","猫猫云已登录",issue.isEmpty()?"同步账号配置后，即可选择节点。":issue,
                        "同步配置",()->app.subs.refresh(account,false,null,app::toast));
                put(body,button("查看账号",false,()->a.showAccount(account)),9);
            }
            return;
        }
        group=profile.group(sub); current=profile.selected(sub,ConnectionPolicy.strict(state)); auto=profile.automatic.contains(group);
        LinearLayout top=column(); top.setPadding(dp(15),dp(3),dp(15),0);
        put(frame,top,0);
        LinearLayout c=card(top,0,12,4);
        LinearLayout pick=dataItem(c,"Layers3",group,sub.optString("name"));
        add(pick,icon("ChevronDown",20,p.muted),20,20); click(pick,this::groups);
        rule(c,0);
        LinearLayout row=actions(c,0);
        row.setMinimumHeight(dp(51));
        boolean smart=sub.optBoolean("smart") && profile.automatic.isEmpty();
        boolean dynamic=auto && current.isEmpty() || profile.automatic.contains(current);
        TextView sm=pill(dynamic?"订阅自动选择":auto?"手动固定":!profile.automatic.isEmpty()?"手动选择":
                smart?"优选 · "+levels[level()]:"开启智能优选",
                dynamic||smart?p.good:p.muted);
        add(row,sm,WRAP_CONTENT,WRAP_CONTENT);
        click(sm,this::smart);
        add(row,action("CircleHelp","节点选择说明",this::smart),39,39);
        fill(row,new Space(a));
        add(row,action("ListFilter","排除关键词",this::filter),43,43);
        add(row,action("SlidersHorizontal","排序",()->menu("排序",ordering,a.nodeSort,k->{a.nodeSort=k;search();})),43,43);
        LinearLayout controls=actions(top,4);
        LinearLayout search=column();
        fill(controls,search);
        EditText input=input(search,"",a.query,"搜索节点或协议",1,false);
        space(controls,9);
        batch=button("批量测速",true,()->{
            if (app.tests.running) {app.tests.stop(); batch.setText("正在取消");}
            else app.tests.start(profile,null,false);
        });
        add(controls,batch,107,46,0,0,6,0,0);
        summary=one("",12,p.muted,false);
        add(top,summary,MATCH_PARENT,25,0,2,3,0,0);
        String reason=app.tests.health.reason;
        TextView detail=one(reason.isEmpty()?"长按节点或点按健康度查看近 7 天记录":reason,12,p.muted,false);
        if (!reason.isEmpty()) click(detail,()->info("节点测速",reason+"\n\n长按节点或点按健康度查看近 7 天记录。"));
        add(top,detail,MATCH_PARENT,24,0,2,0,0,3);
        watch(input,q->{a.query=q;search();});
        list(adapter); search();
        list.setOnItemLongClickListener((parent,view,index,id)->{
            String name=choices.get(index);
            if (app.profile!=profile || !profile.protocols.containsKey(name)) return false;
            showHealth(name);
            return true;
        });
        list.setOnItemClickListener((parent,view,index,id)->{
            String name=choices.get(index);
            if (app.profile!=profile) return;
            app.choose(profile,group,name,false,()->app.toast(name.isEmpty()?"已恢复自动选择":"节点已切换"));
        });
    }
    private int level() { return Math.max(0,Math.min(2,sub.optInt("smartLevel",1))); }
    private void showHealth(String name) {
        show(builder().setTitle("近 7 天健康度").setMessage(name+"\n\n"+app.tests.health.detail(profile,name))
                .setPositiveButton("关闭",null).setNeutralButton("清空全部历史",(d,w)->
                    confirm("清空测速历史","清空本机所有网络和订阅的测速记录？","清空",
                            ()->app.task(()->app.tests.health.clear(app),()->app.toast("已清空测速历史")))),false);
    }
    private void groups() {
        String[] options=profile.groups.keySet().toArray(new String[0]);
        show(builder().setTitle(t("代理组")).setSingleChoiceItems(options,index(options,group),(d,k)->{
            d.dismiss(); String target=options[k];
            if (target.equals(group)) return;
            a.query="";
            String first=profile.first(target,ConnectionPolicy.strict(state));
            if (first.isEmpty()) { app.toast("此组没有可用代理，请选择其他代理组"); return; }
            String choice=profile.automatic.contains(target)?"":first;
            app.choose(profile,target,choice,false,null);
        }).setNegativeButton(t("取消"),null),false);
    }
    private void smart() {
        if (auto) {
            info("订阅自动选择","内核按订阅设定自动选择节点。点列表中的节点可手动锁定，选择「自动选择」恢复。");
            return;
        }
        if (!profile.automatic.isEmpty()) {
            info("订阅自动选择","在代理组或节点列表中选择自动组，内核会按订阅规则测速选线，并应用排除关键词。");
            return;
        }
        boolean on=sub.optBoolean("smart");
        if (!on) {
            boolean eligible=false;
            for (String name:profile.groups.get(group)) {
                if (profile.protocols.containsKey(name) && !excluded.contains(name) &&
                        profile.allowed(group,name,ConnectionPolicy.strict(state))) { eligible=true; break; }
            }
            if (!eligible) { app.toast("当前组没有可优选的节点，请检查代理组和排除关键词"); return; }
        }
        LinearLayout fields=column();
        fields.setPadding(dp(22),dp(6),dp(22),dp(6));
        hint(fields,"连接后每 5 分钟测量此组未排除的节点。参考近 7 天稳定性与本轮延迟，超时会复测确认。手动选节点或换组后关闭。");
        RadioGroup group=new RadioGroup(a);
        String[] descriptions={"减少切换，适合会议","兼顾稳定性与延迟","更快响应延迟变化"};
        for (int i=0;i<levels.length;i++) {
            RadioButton item=new RadioButton(a);
            item.setId(View.generateViewId());
            item.setText(levels[i]+"  ·  "+descriptions[i]);
            item.setTextColor(p.ink);
            item.setTextSize(14);
            item.setMinHeight(dp(46));
            group.addView(item);
        }
        group.check(group.getChildAt(level()).getId());
        put(fields,group,8);
        ScrollView host=new ScrollView(a);
        host.addView(fields);
        android.app.AlertDialog.Builder dialog=builder().setTitle("智能优选").setView(host)
                .setNegativeButton("取消",null).setPositiveButton(on?"保存":"开启智能优选",(d,w)->{
                    int index=group.indexOfChild(group.findViewById(group.getCheckedRadioButtonId()));
                    app.subs.edit(sub.optString("id"),false,null,"smart",true,"smartLevel",index);
                });
        if (on) dialog.setNeutralButton("关闭优选",(d,w)->app.subs.edit(sub.optString("id"),false,null,"smart",false));
        show(dialog,false);
    }
    private void filter() {
        off(()->edit("排除关键词",sub.optString("exclude"),"香港, 日本, 试用",
                "逗号分隔。排除项不参与批量测速和自动优选，手动组仍能选择。最多 64 项。",q->{
                    if (q.length()>1024 || q.split("[,，;；、\\n]+").length>64)
                        throw new IllegalArgumentException("关键词过长或数量超过限制");
                    app.subs.edit(sub.optString("id"),true,null,"exclude",q);
                }));
    }
    private void search() {
        choices.clear();
        String query=Profile.normalized(a.query.trim());
        for (String name:profile.groups.get(group)) {
            if (!profile.allowed(group,name,ConnectionPolicy.strict(state))) continue;
            if (query.isEmpty() || folded.computeIfAbsent(name,n->Profile.normalized(n+" "+profile.type(n))).contains(query))
                choices.add(name);
        }
        // A worker can finish a round while we sort. Compare every pair
        // against one snapshot so the ordering stays transitive.
        if (a.nodeSort==1) {
            Map<String,Integer> delays=new HashMap<>(app.tests.delays);
            choices.sort(Comparator.comparingInt(name->{
                int ms=delays.getOrDefault(name,0);
                return ms>0?ms:Integer.MAX_VALUE;
            }));
        }
        if (a.nodeSort==2) choices.sort(String.CASE_INSENSITIVE_ORDER);
        if (a.nodeSort==3) {
            NodeHealth.Snapshot snapshot=app.tests.health.snapshot();
            choices.sort(Comparator.comparingInt(name->snapshot.order(profile,name)));
        }
        if (query.isEmpty() && auto && !choices.isEmpty()) choices.add(0,"");
        adapter.notifyDataSetChanged();
        summary.setText(choices.isEmpty()?(query.isEmpty()?"此组没有可用代理，请选择其他代理组":"没有匹配的节点"):(choices.size()-(auto&&query.isEmpty()?1:0))+
                " 个候选项  ·  "+ordering[a.nodeSort]+(excluded.isEmpty()?"":"  ·  已排除 "+excluded.size()+" 项"));
    }
    @Override void tick() {
        if (batch==null) return;
        batch.setText(app.tests.running?"停止 "+app.tests.progress():t("批量测速"));
        if (last!=app.tests.delays.size() || auto && current.isEmpty()) {
            last=app.tests.delays.size(); adapter.notifyDataSetChanged();
        }
    }
    @Override int offset() {
        if (list==null || list.getChildCount()==0) return 0;
        return list.getFirstVisiblePosition()*10000+Math.max(0,list.getPaddingTop()-list.getChildAt(0).getTop());
    }
    @Override void restore(int position) {
        if (list!=null && position!=0) list.setSelectionFromTop(position/10000,-(position%10000));
    }
    private final class Cell {
        final LinearLayout outer=column(), row=row(), titles=column();
        final TextView name=one("",14.5f,p.ink,true), type=one("",12,p.muted,false);
        final ImageView marker=tile("Earth"), selected=icon("CircleCheck",18,p.accent);
        final TextView measure=center("",12,p.accent,true);
        Cell() {
            pad(row,12,10); add(outer,row,MATCH_PARENT,71,0,0,0,0,8);
            add(row,marker,38,38); space(row,10); fill(row,titles);
            put(titles,name,0); put(titles,type,4);
            add(row,selected,18,18,0,5,0,0,0);
            add(row,measure,70,44,0,5,0,0,0);
            measure.setFocusable(false);
            row.setDescendantFocusability(ViewGroup.FOCUS_BLOCK_DESCENDANTS);
            outer.setTag(this);
        }
        void bind(String key) {
            boolean chosen=current.equals(key);
            GradientDrawable tile=panel();
            if (chosen) {tile.setStroke(dp(1),p.accent); tile.setColor(p.soft);}
            row.setBackground(tile);
            name.setText(key.isEmpty()?t("自动选择"):key);
            name.setTextColor(chosen?p.accent:p.ink);
            int score=app.tests.health.score(profile,key);
            boolean leaf=profile.protocols.containsKey(key);
            type.setText(key.isEmpty()?(app.traffic.current.isEmpty()?"按订阅策略选择":app.traffic.current):
                    profile.type(key)+(leaf?(score>=0?"  ·  健康度 "+score+" ›":"  ·  健康度 ›"):"")+
                            (excluded.contains(key)?"  ·  已排除":""));
            type.setTextColor(leaf?p.accent:p.muted);
            type.setOnClickListener(leaf?v->{if (app.profile==profile) showHealth(key);}:null);
            type.setClickable(leaf);
            type.setFocusable(false);
            Bitmap flag=a.flags.forName(key);
            if (flag==null) {
                marker.setImageResource(a.icon(key.isEmpty()?"Zap":"Earth")); marker.setColorFilter(p.accent); pad(marker,8,8);
            } else { marker.clearColorFilter(); marker.setImageBitmap(flag); pad(marker,6,6); }
            selected.setVisibility(chosen?View.VISIBLE:View.GONE);
            measure.setVisibility(key.isEmpty()?View.GONE:View.VISIBLE);
            int ms=app.tests.delays.getOrDefault(key,0);
            measure.setText(ms==0?t("测速"):ms<0?"超时":ms+" ms");
            measure.setTextColor(ms==0?p.accent:ms<0?p.red:p.good);
            measure.setBackground(bg(ms==0?p.soft:Palette.alpha(ms<0?p.red:p.good,22),10));
            measure.setOnClickListener(v->{
                if (app.tests.running) app.toast("请等本次测速完成");
                else app.tests.start(profile,key,false);
            });
            measure.setContentDescription("测速 "+key);
        }
    }
    private final class Adapter extends BaseAdapter {
        @Override public int getCount(){return choices.size();}
        @Override public Object getItem(int index){return choices.get(index);}
        @Override public long getItemId(int index){return index;}
        @Override public View getView(int i,View convert,ViewGroup owner) {
            Cell cell=convert==null?new Cell():(Cell)convert.getTag();
            cell.bind(choices.get(i)); return cell.outer;
        }
    }
}
