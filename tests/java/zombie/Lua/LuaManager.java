package zombie.Lua;
/** Mock of zombie.Lua.LuaManager$GlobalObject: the online-players Lua global. */
public class LuaManager {
    public static class GlobalObject {
        public static boolean fail = false;
        public static final java.util.ArrayList online = new java.util.ArrayList();
        public static java.util.ArrayList getOnlinePlayers() {
            if (fail) throw new RuntimeException("mock failure");
            return online;
        }
    }
}
