// 16.14.1: the fail statement of an action block shall not be a concurrent cover.
module top;
  bit clk, a, b;

  assert property (@(posedge clk) a) $display("%0d pass", $time);
  else
    cover property (@(posedge clk) b) $display("%0d fail with b", $time);

  initial begin
    b = 1;
    #5 clk = 1;
    #5 clk = 0;
  end
endmodule
