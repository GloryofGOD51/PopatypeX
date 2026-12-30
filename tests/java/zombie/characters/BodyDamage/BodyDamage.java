package zombie.characters.BodyDamage;
import java.util.ArrayList;
/** Mock of Build 42 zombie.characters.BodyDamage.BodyDamage (capital B package). */
public class BodyDamage {
    public final ArrayList<BodyPart> parts = new ArrayList<>();
    public float overall = 100.0f;
    public boolean infected = false;
    public BodyDamage() { for (int i = 0; i < 16; ++i) parts.add(new BodyPart()); }
    public ArrayList<BodyPart> getBodyParts() { return parts; }
    public BodyPart getBodyPart(BodyPartType type) { return parts.get(type.index); }
    public float getBodyPartHealth(int i) { return parts.get(i).health; }
    public void RestoreToFullHealth() { for (BodyPart p : parts) p.RestoreToFullHealth(); overall = 100.0f; infected = false; }
    public float getOverallBodyHealth() { return overall; }
    public void setOverallBodyHealth(float v) { overall = v; }
    public float getHealth() { return overall; }
    public boolean IsInfected() { return infected; }
    public void setInfected(boolean v) { infected = v; }
    public void Update() {}
}
