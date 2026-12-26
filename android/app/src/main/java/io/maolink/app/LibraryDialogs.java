package io.maolink.app;

import android.widget.EditText;
import android.widget.LinearLayout;
import org.json.JSONArray;
import org.json.JSONObject;
import java.util.ArrayList;
import static io.maolink.app.Util.*;

final class LibraryDialogs {
    private LibraryDialogs() {}
    static void merge(Ui ui) {
        final ArrayList<JSONObject> available=new ArrayList<>();
        JSONArray all=array(ui.app.state,"subscriptions");
        for (int i=0;i<all.length();i++) {
            JSONObject entry=all.optJSONObject(i);
            if (entry.has("blob")) available.add(entry);
        }
        if (available.size()<2) { ui.app.toast("请先导入至少两份有节点的订阅"); return; }
        String[] names=new String[available.size()];
        boolean[] checked=new boolean[names.length];
        for (int i=0;i<names.length;i++) {
            JSONObject entry=available.get(i);
            names[i]=entry.optString("name")+"  ·  "+entry.optInt("count")+" 个节点";
        }
        ui.show(ui.builder().setTitle("合并订阅 · 选择来源").setMultiChoiceItems(names,checked,(d,k,on)->checked[k]=on)
                .setNegativeButton("取消",null).setPositiveButton("下一步",(d,k)->{
                    ArrayList<JSONObject> selected=new ArrayList<>();
                    for (int j=0;j<checked.length;j++) if (checked[j]) selected.add(available.get(j));
                    if (selected.size()<2 || selected.size()>20) { ui.app.toast("请选择 2 至 20 份订阅"); return; }
                    LinearLayout form=ui.column();
                    ui.hint(form,"仅合并节点，完全相同的节点去重，重名节点自动编号。原分组、规则、账号 DNS 和订阅地址不会复制。"+
                            "仅选普通订阅时可手动重新合并。含账号的快照不会关联账号，退出账号后仍保留所选节点及凭据。");
                    EditText name=ui.input(form,"快照名称","合并节点","",1,false);
                    ui.form("合并 "+selected.size()+" 份订阅",form,"生成快照",true,
                            ()->LocalVersions.merge(ui.app,selected,safeName(Ui.value(name))));
                }),true);
    }
    static void backup(Ui ui,JSONObject item) {
        ui.confirm("备份此订阅","本机加密保存节点、分组、服务分流、选线偏好和自定义规则。不会保存登录会话、订阅地址或落地代理。"+
                "删除原订阅后备份仍保留，卸载应用会清除备份。最多 10 份。","创建备份",()->LocalVersions.backup(ui.app,item));
    }
    static void versions(Ui ui) {
        JSONArray all=array(ui.app.state,"localVersions");
        if (all.length()==0) {
            ui.info("备份与历史","展开普通订阅可手动备份。订阅配置更新时自动保留最近 3 个旧版本，全局最多 12 份。"+
                    "所有备份仅在本机有效。");
            return;
        }
        String[] labels=new String[all.length()];
        for (int i=0;i<all.length();i++) {
            JSONObject v=all.optJSONObject(i);
            labels[i]=(v.optBoolean("manual")?"备份":"历史")+" · "+v.optString("name")+" · "+v.optInt("count")+" 个节点\n"+
                    date("yyyy-MM-dd HH:mm:ss",v.optLong("created"));
        }
        ui.show(ui.builder().setTitle("本机备份与历史").setItems(labels,(d,i)->{
            JSONObject v=all.optJSONObject(i);
            int rules=array(v,"rules").length();
            ui.menu("选择操作",new String[]{"恢复为独立订阅","恢复自定义规则（"+rules+" 条）","恢复服务分流","删除此备份"},-1,k->{
                if (k==0) ui.confirm("恢复为独立订阅","将校验节点、分组和偏好，另存为副本。原订阅和全局规则不变。",
                        "恢复",()->LocalVersions.restore(ui.app,v));
                else if (k==1) ui.off(()->ui.confirm("替换自定义规则","将用备份中的 "+rules+
                        " 条规则及启用状态替换当前自定义规则，影响所有订阅。落地代理配置不变。","替换",
                        ()->ui.app.restorePolicy(v,false)));
                else if (k==2) {
                    if (v.optJSONObject("services")==null) { ui.info("服务分流","此版本未备份服务分流，当前设置不变。"); return; }
                    ui.off(()->ui.confirm("替换服务分流","用备份中的服务分流替换全部服务设置？其中 "+
                            object(v,"services").length()+" 类已指定出口，其余跟随订阅。影响所有订阅，自定义规则和落地代理配置不变。",
                            "替换",()->ui.app.restorePolicy(v,true)));
                } else ui.confirm("删除备份","此操作不可撤销，已恢复的订阅和现用设置不受影响。","删除",()->LocalVersions.delete(ui.app,v));
            });
        }).setNegativeButton("关闭",null),true);
    }
}
