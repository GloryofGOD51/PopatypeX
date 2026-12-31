package zombie.inventory;
/** Mock of zombie.inventory.InventoryItem (condition / magazine ammo). */
public class InventoryItem {
    public String type = "";
    public InventoryItem() {}
    public InventoryItem(String type) { this.type = type; }
    public int condition = 100, maxAmmo = 8, currentAmmo = 0;
    public boolean hasCondition = true, hasAmmo = false;
    public void setCondition(int c) { condition = c; }
    public int getMaxAmmo() { if (!hasAmmo) throw new RuntimeException("not a magazine"); return maxAmmo; }
    public int getCurrentAmmoCount() { return currentAmmo; }
    public void setCurrentAmmoCount(int n) { currentAmmo = n; }
    public void setMaxAmmo(int n) { maxAmmo = n; }
}
