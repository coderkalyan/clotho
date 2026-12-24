// $sampled takes no clocking event.
module top;
  bit clk;
  int v = 1;
  int n = 1;

  cover property (@(posedge clk) $sampled(v, @(posedge clk)) == n) $display("tick %0d: holds", n);

  initial begin
    repeat (3) begin
      #5 v = n + 1;
      clk = 1;
      #5 clk = 0;
      n = n + 1;
    end
  end
endmodule
