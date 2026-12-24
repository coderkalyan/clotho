// 14.12: "default clocking b;" makes the existing block b the default.
module t;
  bit clk;
  clocking a @(posedge clk); endclocking
  clocking b @(negedge clk); endclocking
  default clocking b;
  initial repeat (6) #5 clk = !clk;
  initial begin
    ##2;
    $display("%0d", $time);
  end
endmodule
