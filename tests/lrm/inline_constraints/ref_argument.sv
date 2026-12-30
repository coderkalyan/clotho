// A ref argument in the block stands for the variable that was passed. A change that
// pre_randomize() makes to that variable is visible (13.5.2, 18.6.2, 18.7).
module t;
  int lim = 100;

  class C;
    rand bit [15:0] x;

    function void pre_randomize();
      lim = lim + 100;
    endfunction
  endclass

  function automatic int run(C c, ref int n);
    return c.randomize() with { x == n; };
  endfunction

  C c;
  int ret;

  initial begin
    c = new;
    ret = run(c, lim);
    $display("returned %0d: %0d", ret, c.x);
  end
endmodule
