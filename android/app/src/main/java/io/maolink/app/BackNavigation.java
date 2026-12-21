package io.maolink.app;

import android.animation.Animator;
import android.animation.AnimatorListenerAdapter;
import android.animation.ValueAnimator;
import android.graphics.Outline;
import android.graphics.drawable.ColorDrawable;
import android.os.Build;
import android.view.View;
import android.view.ViewGroup;
import android.view.ViewOutlineProvider;
import android.view.animation.DecelerateInterpolator;
import android.widget.FrameLayout;
import android.window.BackEvent;
import android.window.OnBackAnimationCallback;
import android.window.OnBackInvokedCallback;
import android.window.OnBackInvokedDispatcher;
import static android.view.ViewGroup.LayoutParams.MATCH_PARENT;

// Constructed only on API 33+. Keep BackEvent and animation callbacks in the API 34 class.
final class BackNavigation {
    private final MainActivity activity;
    private final OnBackInvokedCallback standard;
    private final Preview preview;
    private OnBackInvokedCallback registered;

    BackNavigation(MainActivity activity) {
        this.activity=activity;
        standard=activity::back;
        preview=Build.VERSION.SDK_INT>=34 ? new Gesture(activity) : null;
    }
    void update() {
        boolean enabled=preview!=null && activity.app.state.optBoolean("predictiveBack",true);
        // At the root Android owns the transition to the launcher. A running
        // connection with "disconnect on exit" still needs explicit confirmation.
        if (!enabled || activity.backTarget()<0 && activity.confirmDisconnect()) register(standard);
        else register(activity.backTarget()>=0 ? preview : null);
    }
    private void register(OnBackInvokedCallback next) {
        if (registered==next) return;
        OnBackInvokedDispatcher dispatcher=activity.getOnBackInvokedDispatcher();
        if (registered!=null) dispatcher.unregisterOnBackInvokedCallback(registered);
        registered=next;
        if (next!=null) dispatcher.registerOnBackInvokedCallback(OnBackInvokedDispatcher.PRIORITY_DEFAULT,next);
    }
    void reset() { if (preview!=null) preview.reset(); }
    void close() { reset(); register(null); }

    private interface Preview extends OnBackInvokedCallback { void reset(); }
    private static final class Gesture implements Preview, OnBackAnimationCallback {
        private final MainActivity activity;
        private FrameLayout from, to;
        private Ui next;
        private int target, direction;
        private float position, radius;
        private final ColorDrawable shade=new ColorDrawable(0xff10162d);
        private ValueAnimator settle;
        private final ViewOutlineProvider outline=new ViewOutlineProvider() {
            @Override public void getOutline(View view,Outline result) {
                result.setRoundRect(0,0,view.getWidth(),view.getHeight(),radius);
            }
        };
        Gesture(MainActivity activity) { this.activity=activity; }

        @Override public void onBackStarted(BackEvent event) {
            if (settle!=null) settle.end();
            reset();
            target=activity.backTarget();
            if (target<0 || !ValueAnimator.areAnimatorsEnabled() || !activity.currentPage.isAttachedToWindow()) return;
            direction=event.getSwipeEdge()==BackEvent.EDGE_RIGHT ? -1 : 1;
            from=activity.currentPage;
            // Build the actual destination below the current page. Navigation,
            // scroll state and any ongoing checks stay untouched until release.
            next=activity.create(target,"");
            to=activity.renderPage(next,target,"");
            to.setForeground(shade);
            to.setImportantForAccessibility(View.IMPORTANT_FOR_ACCESSIBILITY_NO_HIDE_DESCENDANTS);
            to.setPadding(from.getPaddingLeft(),from.getPaddingTop(),from.getPaddingRight(),from.getPaddingBottom());
            ((ViewGroup)from.getParent()).addView(to,0,new FrameLayout.LayoutParams(MATCH_PARENT,MATCH_PARENT));
            to.requestApplyInsets();
            next.restore(activity.offsets[target]);
            next.tick();
            from.setOutlineProvider(outline);
            from.setClipToOutline(true);
            onBackProgressed(event);
        }
        @Override public void onBackProgressed(BackEvent event) {
            if (from!=null && settle==null) move(.62f*Math.max(0f,Math.min(1f,event.getProgress())));
        }
        private void move(float progress) {
            position=progress;
            float depth=Math.min(1f,progress*2f);
            float distance=direction*from.getWidth();
            from.setTranslationX(distance*progress);
            from.setScaleX(1f-.08f*depth);
            from.setScaleY(1f-.08f*depth);
            from.setElevation(next.dp(10)*depth);
            radius=next.dp(22)*depth;
            from.invalidateOutline();
            shade.setAlpha(Math.round(32*(1f-progress)));
        }
        @Override public void onBackCancelled() { if (from!=null) finish(false); }
        @Override public void onBackInvoked() {
            if (settle!=null) settle.end();
            if (from==null) activity.back();
            else finish(true);
        }
        private void finish(boolean commit) {
            if (settle!=null) return;
            if (!commit && position==0f) { reset(); return; }
            settle=ValueAnimator.ofFloat(position,commit?1f:0f);
            settle.setDuration(commit?175:135);
            settle.setInterpolator(new DecelerateInterpolator());
            settle.addUpdateListener(v->move((float)v.getAnimatedValue()));
            settle.addListener(new AnimatorListenerAdapter() {
                @Override public void onAnimationEnd(Animator animation) {
                    if (animation!=settle) return;
                    settle=null;
                    if (commit && target==activity.backTarget()) {
                        ((ViewGroup)from.getParent()).removeView(from);
                        to.setForeground(null);
                        to.setImportantForAccessibility(View.IMPORTANT_FOR_ACCESSIBILITY_AUTO);
                        Ui destination=next;
                        FrameLayout page=to;
                        from=to=null;
                        next=null;
                        activity.commitBack(target,destination,page);
                    } else reset();
                }
            });
            settle.start();
        }
        @Override public void reset() {
            ValueAnimator animation=settle;
            settle=null;
            if (animation!=null) animation.cancel();
            if (from==null) return;
            move(0f);
            from.setClipToOutline(false);
            from.setOutlineProvider(ViewOutlineProvider.BACKGROUND);
            if (to.getParent()!=null) ((ViewGroup)to.getParent()).removeView(to);
            next.leave();
            from=to=null;
            next=null;
        }
    }
}
