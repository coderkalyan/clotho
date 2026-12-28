// With null, a rand handle is a state variable too. The object it refers to gets no hook
// calls, and its own constraints are not checked (18.5.8, 18.6.2, 18.11.1).
module t;
  class Inner;
    rand bit [15:0] v;
    int hooks;
    constraint high { v > 100; }

    function void pre_randomize();
      hooks++;
    endfunction

    function void post_randomize();
      hooks++;
    endfunction
  endclass

  class C;
    rand bit [15:0] x;
    rand Inner inner;
  endclass

  C c;
  int ret;

  initial begin
    c = new;
    c.inner = new;
    c.x = 3;
    c.inner.v = 5;
    ret = c.randomize(null) with { x == 3; };
    $display("returned %0d: %0d, inner %0d, hooks %0d", ret, c.x, c.inner.v, c.inner.hooks);
  end
endmodule
