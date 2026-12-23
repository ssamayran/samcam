package com.samcam.server;

import android.app.Application;
import android.content.AttributionSource;
import android.content.ContentResolver;
import android.content.Context;
import android.content.ContextWrapper;
import android.content.IContentProvider;
import android.content.pm.ApplicationInfo;
import android.os.Binder;
import android.os.Build;
import android.os.Bundle;
import android.os.Looper;

import java.lang.reflect.Constructor;
import java.lang.reflect.Field;
import java.lang.reflect.Method;
import java.lang.reflect.Proxy;

/**
 * Initializes a valid android.app.Application / Context bound to com.android.shell (UID 2000)
 * inside raw app_process without requiring an APK installation.
 *
 * Specifically provides a stub IContentProvider Proxy so Android 14-16 CameraManager /
 * DesktopModeFlags / Settings.Global queries succeed without SecurityException or NPE.
 */
public final class ShellContextHelper {
    private static Context cachedContext;

    private ShellContextHelper() {}

    public static synchronized Context initShellContext() throws Exception {
        if (cachedContext != null) return cachedContext;

        if (Looper.getMainLooper() == null) {
            try {
                Looper.prepareMainLooper();
            } catch (Throwable ignored) {}
        }

        Class<?> atClass = Class.forName("android.app.ActivityThread");
        Object at = null;
        try {
            at = atClass.getMethod("currentActivityThread").invoke(null);
        } catch (Throwable ignored) {}
        if (at == null) {
            at = atClass.getMethod("systemMain").invoke(null);
        }

        Context sysCtx = (Context) atClass.getMethod("getSystemContext").invoke(at);
        Context baseCtx = sysCtx;
        try {
            baseCtx = sysCtx.createPackageContext("com.android.shell", Context.CONTEXT_IGNORE_SECURITY);
        } catch (Throwable ignored) {}

        ShellContext shellCtx = new ShellContext(baseCtx);
        fixContextImpl(sysCtx, shellCtx.getContentResolver());
        fixContextImpl(baseCtx, shellCtx.getContentResolver());

        try {
            Field scField = atClass.getDeclaredField("mSystemContext");
            scField.setAccessible(true);
            scField.set(at, baseCtx);
        } catch (Throwable ignored) {}

        try {
            Class<?> abdClass = Class.forName("android.app.ActivityThread$AppBindData");
            Constructor<?> abdCtor = abdClass.getDeclaredConstructor();
            abdCtor.setAccessible(true);
            Object abd = abdCtor.newInstance();

            ApplicationInfo ai = new ApplicationInfo();
            ai.packageName = "com.android.shell";
            ai.processName = "com.android.shell";
            ai.uid = 2000;

            Field af = abdClass.getDeclaredField("appInfo");
            af.setAccessible(true);
            af.set(abd, ai);

            Field pf = abdClass.getDeclaredField("processName");
            pf.setAccessible(true);
            pf.set(abd, "com.android.shell");

            Field bf = atClass.getDeclaredField("mBoundApplication");
            bf.setAccessible(true);
            bf.set(at, abd);

            Field ia = atClass.getDeclaredField("mInitialApplication");
            ia.setAccessible(true);
            ia.set(at, new ShellApp(shellCtx));
        } catch (Throwable ignored) {}

        cachedContext = shellCtx;
        return cachedContext;
    }

    private static IContentProvider createStubProvider() {
        try {
            Class<?> cls = Class.forName("android.content.IContentProvider");
            return (IContentProvider) Proxy.newProxyInstance(
                cls.getClassLoader(),
                new Class<?>[]{cls},
                (proxy, method, args) -> {
                    String name = method.getName();
                    if ("call".equals(name)) return new Bundle();
                    if ("asBinder".equals(name)) return new Binder();
                    Class<?> rt = method.getReturnType();
                    if (rt == boolean.class) return false;
                    if (rt == int.class) return 0;
                    if (rt == long.class) return 0L;
                    if (rt == float.class) return 0f;
                    if (rt == double.class) return 0d;
                    return null;
                }
            );
        } catch (Throwable t) {
            return null;
        }
    }

    private static void fixContextImpl(Context ctx, ContentResolver resolver) {
        if (ctx == null) return;
        Class<?> c = ctx.getClass();
        while (c != null && !"android.app.ContextImpl".equals(c.getName())) {
            c = c.getSuperclass();
        }
        if (c == null) return;
        for (String f : new String[]{"mBasePackageName", "mOpPackageName"}) {
            try {
                Field fld = c.getDeclaredField(f);
                fld.setAccessible(true);
                fld.set(ctx, "com.android.shell");
            } catch (Throwable ignored) {}
        }
        try {
            Field cr = c.getDeclaredField("mContentResolver");
            cr.setAccessible(true);
            cr.set(ctx, resolver);
        } catch (Throwable ignored) {}
        if (Build.VERSION.SDK_INT >= 31) {
            try {
                Object attr = new AttributionSource.Builder(2000)
                    .setPackageName("com.android.shell")
                    .build();
                Field af = c.getDeclaredField("mAttributionSource");
                af.setAccessible(true);
                af.set(ctx, attr);
            } catch (Throwable ignored) {}
        }
    }

    private static final class ShellContentResolver extends ContentResolver {
        private final IContentProvider stub = createStubProvider();

        ShellContentResolver(Context ctx) {
            super(ctx);
        }

        @SuppressWarnings("unused")
        protected IContentProvider acquireProvider(Context c, String name) {
            return stub;
        }

        @SuppressWarnings("unused")
        public boolean releaseProvider(IContentProvider icp) {
            return true;
        }

        @SuppressWarnings("unused")
        protected IContentProvider acquireUnstableProvider(Context c, String name) {
            return stub;
        }

        @SuppressWarnings("unused")
        public boolean releaseUnstableProvider(IContentProvider icp) {
            return true;
        }

        @SuppressWarnings("unused")
        public void unstableProviderDied(IContentProvider icp) {}
    }

    private static final class ShellContext extends ContextWrapper {
        private final Object attributionSource;
        private final ContentResolver resolver;

        ShellContext(Context base) {
            super(base);
            Object a = null;
            if (Build.VERSION.SDK_INT >= 31) {
                try {
                    a = new AttributionSource.Builder(2000)
                        .setPackageName("com.android.shell")
                        .build();
                } catch (Throwable ignored) {}
            }
            this.attributionSource = a;
            this.resolver = new ShellContentResolver(this);
        }

        @Override
        public String getPackageName() {
            return "com.android.shell";
        }

        @Override
        public String getOpPackageName() {
            return "com.android.shell";
        }

        @Override
        public AttributionSource getAttributionSource() {
            if (Build.VERSION.SDK_INT >= 31 && attributionSource instanceof AttributionSource) {
                return (AttributionSource) attributionSource;
            }
            return super.getAttributionSource();
        }

        @Override
        public Context getApplicationContext() {
            return this;
        }

        @Override
        public ContentResolver getContentResolver() {
            return resolver;
        }
    }

    private static final class ShellApp extends Application {
        ShellApp(Context base) {
            attachBaseContext(base);
        }

        @Override
        public String getPackageName() {
            return "com.android.shell";
        }

        @Override
        public String getOpPackageName() {
            return "com.android.shell";
        }

        @Override
        public ContentResolver getContentResolver() {
            return getBaseContext().getContentResolver();
        }
    }

    /**
     * Reads system property via android.os.SystemProperties reflection.
     */
    public static String getSystemProperty(String key, String fallback) {
        try {
            Class<?> sp = Class.forName("android.os.SystemProperties");
            Method get = sp.getMethod("get", String.class, String.class);
            String val = (String) get.invoke(null, key, fallback);
            return (val == null || val.isEmpty()) ? fallback : val;
        } catch (Throwable t) {
            return fallback;
        }
    }
}
