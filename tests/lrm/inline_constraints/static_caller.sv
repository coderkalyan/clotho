// From a static method the block reads the properties of the object randomized by their own
// names, and static properties of the caller's by either name (8.10, 18.7).
module t;
  class C;
    rand int x, y;
    rand int a[];
  endclass
  class Limit;
    static int low = 3;
    static int high = 5;
    static function int f(C o);
      return o.randomize() with {
        x == local::low;
        y inside {[x:high]};
        foreach (a[i]) a[i] == this.x + i;
        a.size() == 2;
      };
    endfunction
  endclass
  C c;
  int ret;
  initial begin
    c = new;
    ret = Limit::f(c);
    $display("%0d %0d %0d %0d %0d", ret, c.x, c.y inside {[3:5]}, c.a[0], c.a[1]);
  end
endmodule
