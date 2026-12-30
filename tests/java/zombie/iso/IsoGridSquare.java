package zombie.iso;
/** Mock with the same public members as Project Zomboid's zombie.iso.IsoGridSquare. */
public final class IsoGridSquare {
    public int x; public int y; public int z;
    public IsoGridSquare(int x, int y, int z) { this.x = x; this.y = y; this.z = z; }
    public int getX() { return x; }
    public int getY() { return y; }
    public int getZ() { return z; }
}
