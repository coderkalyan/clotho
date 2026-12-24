// 16.14.1: the fail statement can be an immediate assertion.
module top;
  bit clk, a, b;

  assert property (@(posedge clk) a) $display("%0d pass", $time);
  else
    cover (b) $display("%0d fail with b", $time);

  initial begin
    b = 1;
    #5 clk = 1;
    #5 clk = 0;
  end
endmodule
