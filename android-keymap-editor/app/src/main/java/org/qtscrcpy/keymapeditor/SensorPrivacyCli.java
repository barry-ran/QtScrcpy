package org.qtscrcpy.keymapeditor;

import android.os.IBinder;
import java.lang.reflect.InvocationTargetException;
import java.lang.reflect.Method;

/** Invoked by app_process under the ADB shell identity. */
public final class SensorPrivacyCli {
    private SensorPrivacyCli() {}

    public static void main(String[] args) {
        if (args.length != 1 || !(args[0].equals("on") || args[0].equals("off"))) {
            System.out.println("SENSOR_PRIVACY_INVALID_ACTION");
            return;
        }
        try {
            IBinder binder = (IBinder) Class.forName("android.os.ServiceManager")
                    .getMethod("getService", String.class).invoke(null, "sensor_privacy");
            if (binder == null) {
                System.out.println("SENSOR_PRIVACY_UNAVAILABLE");
                return;
            }
            Class<?> api = Class.forName("android.hardware.ISensorPrivacyManager");
            Object service = Class.forName(api.getName() + "$Stub").getMethod("asInterface", IBinder.class)
                    .invoke(null, binder);
            Method getter = api.getMethod("isSensorPrivacyEnabled");
            Method setter = api.getMethod("setSensorPrivacy", boolean.class);
            boolean block = args[0].equals("off");
            // Require a readable global state before changing it, then verify by reading it back.
            if ((boolean) getter.invoke(service) != block) setter.invoke(service, block);
            System.out.println((boolean) getter.invoke(service) ? "SENSOR_PRIVACY_BLOCKED" : "SENSOR_PRIVACY_UNBLOCKED");
        } catch (ReflectiveOperationException | RuntimeException | LinkageError error) {
            Throwable cause = error instanceof InvocationTargetException && error.getCause() != null
                    ? error.getCause() : error;
            System.out.println(cause instanceof SecurityException
                    ? "SENSOR_PRIVACY_DENIED" : "SENSOR_PRIVACY_UNAVAILABLE");
        }
    }
}
