// A false guard prevents the creation of a constraint that would read through a null
// handle, in an if and in an implication (18.5.12).
module t;
  class D;
    bit [7:0] v;
  endclass

  class C;
    rand bit [7:0] x, y;
    D d;
    constraint c1 { if (d != null) x == d.v; }
    constraint c2 { (d != null) -> y == d.v; }
  endclass

  C c;
  int ret;

  initial begin
    c = new;
    ret = c.randomize();
    $display("null returned %0d", ret);
    c.d = new;
    c.d.v = 200;
    ret = c.randomize();
    $display("object returned %0d: %0d %0d", ret, c.x, c.y);
  end
endmodule
