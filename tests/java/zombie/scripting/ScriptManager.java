package zombie.scripting;
import java.util.ArrayList;
import zombie.scripting.objects.Item;
/** Mock of Build 42 zombie.scripting.ScriptManager: the static instance + getAllItems(). */
public class ScriptManager {
    public static final ScriptManager instance = new ScriptManager();
    public static final ArrayList<Item> items = new ArrayList<>();
    public ArrayList<Item> getAllItems() { return items; }
}
