package zombie.characters.BodyDamage;
/** Mock of Build 42 zombie.characters.BodyDamage.BodyPart (health 0..100). */
public class BodyPart {
    public float health = 100.0f;
    public float getHealth() { return health; }
    public void SetHealth(float v) { health = v; }
    public void RestoreToFullHealth() { health = 100.0f; }
    public void AddDamage(float v) { health = Math.max(0f, health - v); }
}
