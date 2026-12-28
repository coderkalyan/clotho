// A local or protected member that the code around the call may not access is skipped, and
// the name is the caller's. It makes no difference whether the class of the object declares
// the member or inherits it (8.18, 18.7).
module t;
  class C;
    rand bit [15:0] x;
    local int n = 1;
    protected int p = 2;
  endclass

  class D extends C;
  endclass

  C c;
  D d;
  int n = 100;
  int p = 200;
  int ret;

  initial begin
    c = new;
    d = new;
    ret = c.randomize() with { x == n; };
    $display("local: %0d, %0d", ret, c.x);
    ret = c.randomize() with { x == p; };
    $display("protected: %0d, %0d", ret, c.x);
    ret = d.randomize() with { x == n + p; };
    $display("inherited: %0d, %0d", ret, d.x);
  end
endmodule
