package zombie.scripting.objects;
/** Mock of Build 42 zombie.scripting.objects.Item. */
public class Item {
    public final String fullName, displayName, module;
    public final boolean obsolete, hidden;
    public Item(String fullName, String displayName, String module, boolean obsolete, boolean hidden) {
        this.fullName = fullName; this.displayName = displayName; this.module = module;
        this.obsolete = obsolete; this.hidden = hidden;
    }
    public String getFullName() { return fullName; }
    public String getDisplayName() { return displayName; }
    public String getModuleName() { return module; }
    public boolean getObsolete() { return obsolete; }
    public boolean isHidden() { return hidden; }
}
