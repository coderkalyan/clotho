// A `ref` formal in the block is a state variable: the block reads the value of the variable that
// was passed (13.5.2, 18.3, 18.7).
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
    bit [7:0] w[2];
    o = new;
    v = 9;
    f(o, v);
    $display("scalar: %0d %0d %0d %0d", ret, o.y, v, o.x > 100);
    w = '{3, 4};
    each(o, w);
    $display("array: %0d %0d %0d %0d", ret, o.a[0], o.a[1], o.x);
  end
endmodule
