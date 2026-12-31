package zombie.iso;

/** Mock of zombie.iso.IsoLightSource: a light source registered in an IsoCell. */
public class IsoLightSource {
    public int x, y, z;
    public float r, g, b;
    public int radius;
    public boolean active = true;

    public IsoLightSource(int x, int y, int z, float r, float g, float b, int radius) {
        this.x = x;
        this.y = y;
        this.z = z;
        this.r = r;
        this.g = g;
        this.b = b;
        this.radius = radius;
    }

    public int getX() { return x; }
    public void setX(int x) { this.x = x; }
    public int getY() { return y; }
    public void setY(int y) { this.y = y; }
    public int getZ() { return z; }
    public void setZ(int z) { this.z = z; }
    public float getR() { return r; }
    public void setR(float r) { this.r = r; }
    public float getG() { return g; }
    public void setG(float g) { this.g = g; }
    public float getB() { return b; }
    public void setB(float b) { this.b = b; }
    public int getRadius() { return radius; }
    public void setRadius(int radius) { this.radius = radius; }
    public boolean isActive() { return active; }
    public void setActive(boolean active) { this.active = active; }
}
