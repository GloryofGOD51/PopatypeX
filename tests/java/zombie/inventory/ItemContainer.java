package zombie.inventory;
import java.util.ArrayList;
/** Mock of Build 42 zombie.inventory.ItemContainer (AddItem(String) creates from scripts). */
public class ItemContainer {
    public final ArrayList<String> added = new ArrayList<>();
    public zombie.scripting.objects.Item scriptFor(String type) {
        for (zombie.scripting.objects.Item it : zombie.scripting.ScriptManager.items)
            if (it.getFullName().equals(type)) return it;
        return null;
    }
    public InventoryItem AddItem(String type) {
        if (scriptFor(type) == null) return null;  // unknown type -> the game refuses too
        added.add(type);
        return new InventoryItem(type);
    }
}
