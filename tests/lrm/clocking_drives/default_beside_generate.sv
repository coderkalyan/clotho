// 14.12: a default clocking in a generate block does not override the module's
// own; it is a second one.
module t;
  bit clk;
  default clocking a @(posedge clk); endclocking
  if (1) begin : g
    default clocking b @(negedge clk); endclocking
  end
endmodule
