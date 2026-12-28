// A call with an inline block in pre_randomize() does not disturb the inline block of the
// call that runs the hook (18.6.2, 18.7).
module t;
  class C;
    rand bit [15:0] x;
    C inner;
    int inner_ret;

    function void pre_randomize();
      if (inner != null) inner_ret = inner.randomize() with { x == 100; };
    endfunction
  endclass

  C outer;
  int ret;

  initial begin
    outer = new;
    outer.inner = new;
    ret = outer.randomize() with { x == 200; };
    $display("inner: %0d, %0d", outer.inner_ret, outer.inner.x);
    $display("outer: %0d, %0d", ret, outer.x);
  end
endmodule
