// An inline block uses the automatic variables of the activation that makes the call, also
// after a nested activation has made the same call (6.21, 18.7).
module t;
  class C;
    rand bit [15:0] x;
  endclass

  function automatic void run(C c, int n);
    int ret;
    for (int step = 0; step < 2; step++) begin
      ret = c.randomize() with { x == 10 * n + step; };
      $display("n=%0d step=%0d: %0d, %0d", n, step, ret, c.x);
      if (step == 0 && n > 1) run(c, n - 1);
    end
  endfunction

  C c;

  initial begin
    c = new;
    run(c, 2);
  end
endmodule
