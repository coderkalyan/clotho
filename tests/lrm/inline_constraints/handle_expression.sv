// The object can be given by an expression. Names are looked up in the class of that
// expression, and the expression is evaluated once (18.7, A.8.2).
module t;
  class Inner;
    rand bit [15:0] x;
  endclass

  class Outer;
    int x = 5;
    Inner inner;
  endclass

  Outer o;
  Inner list[2];
  int calls;
  int ret;

  function automatic Inner pick(int i);
    calls++;
    return list[i];
  endfunction

  initial begin
    o = new;
    o.inner = new;
    foreach (list[i]) list[i] = new;
    ret = o.inner.randomize() with { x == 100; };
    $display("member: %0d, %0d", ret, o.inner.x);
    ret = pick(1).randomize() with { x == 200; };
    $display("function: %0d, %0d, calls %0d", ret, list[1].x, calls);
  end
endmodule
