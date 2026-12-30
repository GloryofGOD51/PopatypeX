package zombie.characters.BodyDamage;
/** Mock of Build 42 BodyPartType (index based). */
public class BodyPartType {
    public final int index;
    private BodyPartType(int i) { index = i; }
    public int ToIndex(BodyPartType t) { return t.index; }
    public static BodyPartType FromIndex(int i) { return new BodyPartType(i); }
}
