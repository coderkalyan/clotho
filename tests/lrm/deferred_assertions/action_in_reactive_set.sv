// 16.4, 4.4.2.8, 4.5: the action runs in the reactive region set, so its nonblocking
// assignment is done in the Re-NBA region, before design code sees the change of x.
module top;
  bit x, r;
  task act();
    x = 1;
    r <= 1;
  endtask
  always @(x) $display("x=%0d r=%0d", x, r);
  initial begin
    #1;
    a1: assert #0 (0) else act();
    #1 $finish;
  end
endmodule
