// pre_randomize() can execute the same call again for another object. Each activation keeps
// its own object and its own values for the block (13.4.2, 18.6.2, 18.7).
module t;
  class C;
    rand bit [15:0] x;
    C inner;
    int inner_ret;

    function void pre_randomize();
      if (inner != null) inner_ret = fill(inner, 100);
    endfunction
  endclass

  function automatic int fill(C c, int n);
    return c.randomize() with { x == n; };
  endfunction

  C outer;
  int ret;

  initial begin
    outer = new;
    outer.inner = new;
    ret = fill(outer, 200);
    $display("inner: %0d, %0d", outer.inner_ret, outer.inner.x);
    $display("outer: %0d, %0d", ret, outer.x);
  end
endmodule
