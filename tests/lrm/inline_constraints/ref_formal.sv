// A `ref` formal in the block is a state variable, also where it refers to a random
// variable of the object, which the call gives a new value (13.5.2, 18.3, 18.7).
module t;
  class C;
    rand bit [7:0] x, y;
    rand bit [7:0] a[2];
  endclass

  int ret;

  function automatic void f(C c, ref bit [7:0] r);
    ret = c.randomize() with { y == r; x > 100; };
  endfunction

  function automatic void each(C c, ref bit [7:0] r[2]);
    ret = c.randomize() with { foreach (r[i]) a[i] == r[i]; x == r[1]; };
  endfunction

  initial begin
    C o;
    bit [7:0] v;
    o = new;
    o.x = 7;
    f(o, o.x);
    $display("own: %0d %0d %0d", ret, o.y, o.x > 100);
    v = 9;
    f(o, v);
    $display("caller's: %0d %0d %0d", ret, o.y, v);
    o.a = '{3, 4};
    each(o, o.a);
    $display("array: %0d %0d %0d %0d", ret, o.a[0], o.a[1], o.x);
  end
endmodule
