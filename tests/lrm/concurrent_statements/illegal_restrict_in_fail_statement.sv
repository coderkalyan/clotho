// 16.14.1, 16.14.4: restrict has the semantics of assume, so an action block shall not include it.
module top;
  bit clk, a, b;

  assert property (@(posedge clk) a) $display("%0d pass", $time);
  else
    restrict property (@(posedge clk) b);

  initial begin
    b = 1;
    #5 clk = 1;
    #5 clk = 0;
  end
endmodule
