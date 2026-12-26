package io.maolink.app;

import android.app.AlertDialog;
import android.content.*;
import android.database.Cursor;
import android.net.Uri;
import android.provider.OpenableColumns;
import android.text.InputFilter;
import android.view.*;
import android.widget.*;
import org.json.*;
import java.util.*;
import static android.view.ViewGroup.LayoutParams.*;
import static io.maolink.app.Profile.*;
import static io.maolink.app.Util.*;
import static io.maolink.app.Subscriptions.*;

final class Sources extends Ui {
    private static final String[] FREQ={"手动更新","每 1 小时","每 6 小时","每 12 小时","每 24 小时","每 72 小时"};
    private static final int[] HOURS={0,1,6,12,24,72};
    Sources(MainActivity a){super(a);}
    @Override void build() {
        page();
        JSONArray items=array(state,"subscriptions");
        boolean first=items.length()==0, hasAccount=false;
        for (int i=0;i<items.length();i++) if (account(items.optJSONObject(i))) hasAccount=true;
        if (first) {
            LinearLayout intro=card(body,5,21,24);
            intro.setGravity(Gravity.CENTER_HORIZONTAL);
            add(intro,icon("brand",60,0),60,60);
            add(intro,center(t("添加第一份订阅"),21,p.ink,true),MATCH_PARENT,35,0,0,13,0,0);
            TextView help=hint(intro,"登录猫猫云，或直接导入已有配置。");
            help.setGravity(Gravity.CENTER);
            add(intro,button("登录猫猫云",true,()->login(0,"","")),MATCH_PARENT,48,0,0,20,0,0);
            heading(body,"手动订阅");
        } else {
            if (sub.has("id")) {
                heading(body,"当前订阅"); entryCard(sub,true);
            }
            if (items.length()>(sub.has("id")?1:0)) {
                heading(body,sub.has("id")?"其他订阅":"已保存的账号与订阅");
                for (int i=0;i<items.length();i++) {
                    JSONObject item=items.optJSONObject(i);
                    if (!item.optString("id").equals(state.optString("active"))) entryCard(item,false);
                }
            }
            heading(body,"添加订阅");
        }
        LinearLayout c=card();
        if (!first && !hasAccount) {
            link(c,"Cat","登录猫猫云","同步账号与套餐",()->login(0,"",""));
            rule(c,47);
        }
        link(c,"Link2","链接或粘贴","HTTPS 订阅、节点链接、Base64 或配置文本",()->paste("","",null));
        rule(c,47);
        link(c,"FolderOpen","本地文件","YAML、JSON、TXT 或 CONF",a::openDocument);
        if (items.length()>=2) {
            rule(c,47);
            link(c,"Layers3","合并订阅","选择多个来源，生成独立节点快照",()->LibraryDialogs.merge(this));
        }
        if (!first || array(state,"localVersions").length()>0) {
            rule(c,47);
            link(c,"Clock3","备份与历史",array(state,"localVersions").length()+" 份本机加密快照",()->LibraryDialogs.versions(this));
        }
        if (app.subs.pending.equals("new")) hint(body,"正在读取并校验配置…");
        LinearLayout line=actions(body,17); pad(line,8,0);
        add(line,icon("LockKeyhole",16,p.muted),16,16); space(line,8);
        fill(line,text("订阅与凭据在本机加密保存。只导入你信任的来源。",12,p.muted,false));
    }
    @Override void tick() {
        if (app.observer==a && a.screen==this && account(sub)) app.subs.refreshUsage(false);
    }
    private static String stamp(long at) { return at>0?date("yyyy-MM-dd HH:mm:ss",at):"—"; }
    private static String reset(JSONObject info) {
        String raw=info.optString("reset");
        if (!raw.isEmpty() && !raw.equals("0")) return Services.time(raw);
        int days=info.optInt("days",-1);
        long at=info.optLong("usageAt");
        if (days<0 || days>36500 || at<=0) return "未提供";
        Calendar day=Calendar.getInstance();
        day.setTimeInMillis(at);
        day.add(Calendar.DATE,days);
        return "预计 "+date("yyyy-MM-dd",day.getTimeInMillis());
    }
    private static double amount(String value,boolean units) {
        java.util.regex.Matcher match=java.util.regex.Pattern.compile(
                "^([0-9]+(?:[.][0-9]+)?)\\s*([KMGTPE]?)I?B?$").matcher(value.trim().toUpperCase(Locale.ROOT));
        if (!match.matches() || units && value.matches("[0-9.]+") && !value.matches("0+(?:[.]0+)?")) return Double.NaN;
        return Math.scalb(Double.parseDouble(match.group(1)),10*"BKMGTPE".indexOf(match.group(2)));
    }
    private void plan(LinearLayout c,JSONObject item,boolean current) {
        JSONObject info=object(item,"account");
        rule(c,0);
        LinearLayout head=actions(c,9);
        fill(head,one(info.optString("plan","我的套餐"),15,p.ink,true));
        if (current) add(head,action("RefreshCcw","刷新用量",()->app.subs.refreshUsage(true)),36,36);
        String used=info.optString("used"),left=info.optString("left"),total=info.optString("total");
        double percent=Double.NaN;
        try { percent=100-Double.parseDouble(info.optString("percent").replace("%","")); }
        catch (NumberFormatException ignored) {}
        if (!(percent>=0 && percent<=100)) {
            boolean units=(used+total+left).matches(".*[a-zA-Z].*");
            double consumed=amount(used,units), limit=amount(total,units), remaining=amount(left,units);
            if (!(limit>0)) limit=consumed+remaining;
            if (limit>0) percent=100*(Double.isNaN(consumed)?limit-remaining:consumed)/limit;
        }
        if (percent>=0 && percent<=100) {
            LinearLayout meter=actions(c,4);
            ProgressBar bar=new ProgressBar(a,null,android.R.attr.progressBarStyleHorizontal);
            bar.setMax(1000); bar.setProgress((int)Math.round(percent*10));
            bar.setProgressTintList(android.content.res.ColorStateList.valueOf(percent>=90?p.red:p.accent));
            fill(meter,bar); space(meter,9);
            add(meter,one(String.format(Locale.ROOT,"已用 %.1f%%",percent),12,p.ink,true),WRAP_CONTENT,WRAP_CONTENT);
        }
        put(c,text("已用 "+Services.quantity(used)+" / "+Services.quantity(total)+
                "    剩余 "+Services.quantity(left),13,p.ink,true),5);
        hint(c,"到期时间    "+Services.time(info.optString("expires"))+"\n下次重置    "+reset(info)+
                "\n用量更新    "+stamp(info.optLong("usageAt"))+"\n节点更新    "+stamp(item.optLong("at")));
        space(c,12);
    }
    private void entryCard(JSONObject item,boolean current) {
        String id=item.optString("id");
        boolean open=a.expanded.equals(id), login=account(item), usable=item.has("blob");
        LinearLayout c=card();
        LinearLayout title=actions(c,0); pad(title,0,13);
        add(title,tile(login?"Cat":item.optString("kind").equals("file")?"FileText":"Cloud"),39,39);
        space(title,11); LinearLayout labels=column(); fill(title,labels);
        put(labels,one(item.optString("name"),15,p.ink,true),0);
        String detail=usable?item.optInt("count")+" 个节点"+(login?"":"  ·  "+shortDate(item.optLong("at"))):"已登录  ·  待同步节点";
        String issue=item.optString("profileIssue");
        boolean syncing=app.subs.pending.equals(id);
        if (!issue.isEmpty()) detail=usable?item.optInt("count")+" 个节点  ·  正在使用缓存":"已登录  ·  配置未就绪";
        put(labels,one(syncing?"正在同步并校验配置…":detail,12,syncing||issue.isEmpty()?p.muted:p.red,false),4);
        space(title,5);
        if (current) add(title,icon("CircleCheck",18,p.good),18,18);
        space(title,6); add(title,icon(open?"ChevronDown":"ChevronRight",18,p.muted),18,18);
        click(title,()->{a.expanded=open?"":id; a.changed();});
        if (login) plan(c,item,current);
        if ("url".equals(item.optString("kind"))) {
            PlanUsage plan=new PlanUsage(item,System.currentTimeMillis());
            if (!plan.summary().isEmpty()) {
                put(c,text(plan.summary(),13,plan.warnings.isEmpty()?p.ink:p.red,true),2);
                space(c,8);
                if (open) hint(c,(plan.used<0?"":"已用 "+fmt(plan.used)+"  ·  ")+
                        (plan.expiry==0?"":"到期 "+date("yyyy-MM-dd HH:mm",plan.expiry)+"  ·  ")+"套餐信息随订阅更新");
            } else if (open) hint(c,"服务商未提供套餐信息");
        }
        if (!open) return;
        rule(c,0);
        String source=login?item.optString("loadedFrom",caption(item)):caption(item);
        if (!syncing && !issue.isEmpty()) put(c,text(issue,13,p.red,false),10);
        if (!usable && issue.isEmpty()) hint(c,syncing?"正在获取账号配置…":"点击「同步配置」获取当前账号的节点。");
        if (usable) hint(c,source+"  ·  "+item.optInt("rules")+" 条规则"+(item.optBoolean("nodesOnly")?"  ·  仅节点":"")+
                (item.optInt("skipped")>0?"  ·  已忽略 "+item.optInt("skipped")+" 项":""));
        if (login) {
            LinearLayout services=actions(c,10);
            act(services,"服务中心",false,()->{a.servicePage="notice";a.open("服务中心");});
            act(services,"我的设备",false,()->{a.servicePage="devices";a.open("我的设备");});
        }
        LinearLayout buttons=actions(c,11);
        if (!current && usable) act(buttons,"切换",true,()->a.chooseSubscription(id));
        if (item.has("mergedFrom")) act(buttons,"重新合并",current,()->offCurrent(current,()->confirm("重新合并",
                "用原来选定的 "+array(item,"mergedFrom").length()+" 份本机配置重新生成节点。请先更新各来源，合并不会访问订阅地址。"+
                        "校验成功后更新快照，有变更时保留旧版本。","重新合并",()->LocalVersions.refresh(app,item))));
        else if (item.optString("kind").equals("text")) act(buttons,"重新粘贴",current,()->offCurrent(current,()->paste(item.optString("name"),"",item)));
        else act(buttons,login?"同步配置":"更新",current || !usable,()->offCurrent(current,()->refreshItem(item)));
        if (usable) act(buttons,"导出",false,()->export(item));
        if (item.optString("kind").equals("url")) {
            int index=0; for (int i=0;i<HOURS.length;i++) if (HOURS[i]==item.optInt("hours")) index=i;
            final int selected=index;
            option(c,"Clock3","自动更新",FREQ[selected],()->menu("更新频率",FREQ,selected,k->app.subs.edit(id,false,null,"hours",HOURS[k])));
        }
        LinearLayout footer=actions(c,8);
        if (!login && usable) act(footer,"备份",false,()->LibraryDialogs.backup(this,item));
        if (!login) act(footer,"重命名",false,()->edit("重命名",item.optString("name"),"订阅名称","",name->{
            if (safeName(name).isEmpty()) throw new IllegalArgumentException("请填写订阅名称");
            app.subs.edit(id,false,null,"name",name);
        }));
        String remove=login?"退出账号":"删除订阅";
        TextView button=act(footer,remove,false,()->offCurrent(current,()->confirm(remove,
                login?"此设备将移除账号会话和本机缓存。独立合并快照不受影响。":"将删除本机订阅。原始文件及独立快照不受影响，旧版本可在「备份与历史」单独删除。",
                remove,()->{a.expanded="";app.subs.remove(id);})));
        button.setTextColor(p.red); space(c,6);
    }
    private void offCurrent(boolean current,Runnable next) { if (current) off(next); else next.run(); }
    private void refreshItem(JSONObject item) {
        app.subs.refresh(item,false,()->{
            JSONObject saved=entry(app.state,item.optString("id"));
            if (saved==null) return;
            String issue=saved.optString("profileIssue");
            if (!issue.isEmpty()) {
                a.expanded=saved.optString("id");
                if (!a.isDestroyed() && !a.isFinishing() && a.tab==MainActivity.SUBS)
                    info("配置未更新",issue+(saved.has("blob")?"\n\n已保留上一次的配置。":""));
            } else app.toast("已更新订阅，"+saved.optInt("count")+" 个节点");
        },error->{
            if (a.isDestroyed()) return;
            String message=error+(item.has("blob")?"\n\n已保留上一次的配置。":"");
            if (item.optString("kind").equals("file"))
                confirm("更新失败",message,"重新选择文件",()->a.openDocument(item.optString("id")));
            else info("更新失败",message);
        });
    }
    private void export(JSONObject item) {
        app.task(()->{
            int[] formats=Native.exportFormats(app.subs.read(item).config);
            String[] labels=new String[formats.length];
            for (int i=0;i<formats.length;i++) labels[i]=EXPORTS[formats[i]];
            app.ui(()->{
                if (a.isDestroyed() || a.isFinishing() || a.tab!=MainActivity.SUBS) return;
                menu("导出节点",labels,-1,k->confirm("明文导出",
                        "仅导出节点和连接凭据，不含原分组与分流规则。请妥善保管文件。","选择保存位置",
                        ()->saveExport(item,formats[k])));
            });
        },null);
    }
    private void saveExport(JSONObject item,int format) {
        app.task(()->{
            JSONObject saved=entry(app.state,item.optString("id"));
            if (saved==null || !saved.optString("blob").equals(item.optString("blob")))
                throw new IllegalArgumentException("订阅已变更，请重新选择导出格式");
            byte[] content=Native.export(app.subs.read(saved).config,format);
            String ext=new String[]{"yaml","txt","txt","json"}[format];
            app.ui(()->a.saveDocument("MaoLink-"+date("yyyyMMdd",System.currentTimeMillis())+"."+ext,content));
        },null);
    }
    void file(Uri uri,String replacementId) {
        if (!replacementId.isEmpty()) {
            JSONObject old=entry(app.state,replacementId);
            if (old==null || !"file".equals(old.optString("kind"))) {app.toast("原订阅已移除");return;}
            confirm("重新选择文件","校验成功后更新「"+old.optString("name")+"」的文件来源与节点。","更新",
                    ()->refreshItem(set(copy(old),"origin",uri.toString())));
            return;
        }
        app.network.execute(()->{
            String label="";
            try (Cursor cursor=a.getContentResolver().query(uri,new String[]{OpenableColumns.DISPLAY_NAME},null,null,null)) {
                if (cursor!=null && cursor.moveToFirst()) label=safeName(cursor.getString(0));
            } catch (Exception ignored) {}
            String name=label;
            app.ui(()->{
                if (a.isDestroyed() || a.tab!=MainActivity.SUBS) return;
                edit("本地文件",name,"订阅名称","读取所选 UTF-8 配置文件，最多 12 MB。",value->
                        importSource(source("file",uri.toString(),safeName(value)),null));
            });
        });
    }
    private void paste(String name,String initial,JSONObject existing) {
        LinearLayout fields=column();
        EditText title=existing==null ? input(fields,"订阅名称",name,"可选",1,false) : null;
        EditText text=input(fields,"链接或配置",initial,"https://…\n也可以粘贴节点链接或完整配置",5,false);
        text.setFilters(new InputFilter[]{new InputFilter.LengthFilter(LIMIT)});
        LinearLayout tools=actions(fields,6);
        act(tools,"粘贴",false,()->{
            ClipboardManager clipboard=a.getSystemService(ClipboardManager.class);
            ClipData clip=clipboard.getPrimaryClip();
            if (clip==null || clip.getItemCount()==0 || clip.getItemAt(0).getText()==null) {
                app.toast("剪贴板没有文本"); return;
            }
            CharSequence raw=clip.getItemAt(0).getText();
            if (raw.length()>LIMIT) {app.toast("配置过大，请选择本地文件"); return;}
            text.setText(raw);
        });
        act(tools,"清空",false,()->text.setText(""));
        hint(fields,"订阅地址仅支持 HTTPS。地址中的参数会在本机加密保存。");
        form("链接或粘贴",fields,"导入",true,()->{
            String raw=value(text), label=title!=null?safeName(value(title)):name;
            if (raw.isEmpty()) throw new IllegalArgumentException("请粘贴链接或配置");
            if (raw.matches("(?i)^https?://\\S+$")) {
                if (existing!=null) throw new IllegalArgumentException("此操作仅替换粘贴文本，请作为新订阅添加链接");
                String host=https(raw).getHost();
                confirm("获取订阅","将从 "+host+" 下载订阅，请确认你信任此来源。","继续",()->
                        importSource(source("url",raw,label),null));
            } else {
                JSONObject source=existing==null?source("text","",label):existing;
                importSource(source,bytes(raw));
            }
        });
    }
    private void importSource(JSONObject item,byte[] content) {
        if (!item.has("id") && !"text".equals(item.optString("kind"))) {
            JSONObject old=bySource(app.state,item.optString("kind"),item.optString("origin"));
            if (old!=null) {
                offCurrent(old.optString("id").equals(app.state.optString("active")),()->confirm("来源已存在",
                        "更新已保存的订阅「"+old.optString("name")+"」？","更新",()->refreshItem(old)));
                return;
            }
        }
        app.subs.submit(item,content,"","",true,()->imported(item),error->{
            if (a.isDestroyed()) return;
            if (!item.optBoolean("nodesOnly") && !item.has("id") &&
                    (error.contains("规则") || error.contains("组") || error.contains("分流") ||
                            error.contains("不支持") || error.contains("提供器"))) {
                confirm("无法保留原分流",error+"\n\n仅导入节点会舍弃原有分组和规则，使用默认单组。","仅导入节点",
                        ()->importSource(set(copy(item),"nodesOnly",true),content));
            } else info("导入失败",error);
        });
    }
    private void imported(JSONObject item) {
        if (a.isDestroyed()) return;
        if (account(item)) {
            JSONObject saved=bySource(app.state,"account",item.optString("origin"));
            if (saved!=null && !saved.has("blob")) {
                a.expanded=saved.optString("id");
                app.toast(saved.optString("profileIssue","已登录，请同步配置"));
                return;
            }
        }
        boolean current=app.status==App.OFF;
        app.toast(current?"订阅已载入":"已保存到订阅列表，当前连接保持不变");
        if (a.tab==MainActivity.SUBS && current && !item.has("id")) a.tab(MainActivity.HOME);
    }
    private void login(int mode,String root,String mail) {
        String title=new String[]{"登录猫猫云","注册账号","重置密码"}[mode];
        LinearLayout fields=column();
        EditText address=input(fields,"服务地址",root,"https://…",1,false);
        TextView detect=button("自动查找服务地址",false,null);
        click(detect,()->{
            detect.setEnabled(false); detect.setText("查找中…");
            app.network.execute(()->{
                try { String found=Account.discover(); app.ui(()->address.setText(found)); }
                catch (Exception ex) { app.toast(message(ex)); }
                finally { app.ui(()->{detect.setEnabled(true); detect.setText("自动查找服务地址");}); }
            });
        });
        put(fields,detect,7);
        EditText email=input(fields,"邮箱",mail,"name@example.com",1,false);
        EditText password=input(fields,mode==2?"新密码":"密码","","",1,true);
        EditText verification=mode==0?null:input(fields,"邮箱验证码","","",1,false);
        EditText invitation=mode==1?input(fields,"邀请码","","可选",1,false):null;
        if (mode!=0) {
            TextView send=button("发送验证码",false,()->{
                String base=Account.base(value(address)), user=mailbox(email);
                confirm("发送验证码","确认由 "+https(base).getHost()+" 向所填邮箱发送验证码？","发送",()->
                        app.network.execute(()->{
                            try { new Account(obj("origin",base)).verification(user); app.toast("验证码请求已发送"); }
                            catch (Exception ex) { app.toast(message(ex)); }
                        }));
            });
            put(fields,send,8);
        }
        hint(fields,"登录前请核对服务域名。密码仅用于本次请求，本机加密保存账号会话。");
        LinearLayout links=actions(fields,9);
        AlertDialog dialog=form(title,fields,mode==0?"登录导入":"提交",true,()->{
            String base=Account.base(value(address)), user=mailbox(email), pass=password.getText().toString();
            String code=verification==null?"":value(verification), invite=invitation==null?"":value(invitation);
            if (pass.isEmpty() || mode!=0 && code.isEmpty()) throw new IllegalArgumentException("请填写完整的登录或验证信息");
            confirm(title,"确认向 "+https(base).getHost()+" 提交本次"+title+"信息？","继续",()->{
                JSONObject item=source("account",base,"猫猫云");
                if (mode==0) {
                    app.subs.submit(item,null,user,pass,true,()->imported(item),failed->{
                        if (!a.isDestroyed()) info("登录导入未完成",failed);
                    });
                } else {
                    app.network.execute(()->{
                        try {
                            new Account(item).register(mode==2,user,pass,code,invite);
                            app.ui(()->{if (!a.isDestroyed()) {app.toast("已提交，请重新登录");login(0,base,user);}});
                        } catch (Exception error) {app.toast(message(error));}
                    });
                }
            });
        });
        if (mode==0) {
            act(links,"注册账号",false,()->{dialog.dismiss();login(1,value(address),value(email));});
            act(links,"忘记密码",false,()->{dialog.dismiss();login(2,value(address),value(email));});
        }
    }
    private String mailbox(EditText email) {
        String value=value(email);
        if (!android.util.Patterns.EMAIL_ADDRESS.matcher(value).matches()) throw new IllegalArgumentException("请输入有效邮箱");
        return value;
    }
}
