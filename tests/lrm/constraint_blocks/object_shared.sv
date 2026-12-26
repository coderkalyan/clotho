// Two handles to one object give one variable: a.v and b.v are always equal (18.5.8).
module t;
  class Inner;
    rand bit [3:0] v;
  endclass

  class Outer;
    rand Inner a, b;
    constraint c { a.v + b.v == 5'd6; }
  endclass

  Outer o;
  int ret;

  initial begin
    o = new;
    o.a = new;
    o.b = o.a;
    ret = o.randomize();
    $display("returned %0d: %0d %0d", ret, o.a.v, o.b.v);
    ret = o.randomize() with { a.v != b.v; };
    $display("different values returned %0d", ret);
  end
endmodule
