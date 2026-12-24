// 14.12: a program may have a default clocking.
program p(input logic clk);
  default clocking cb @(posedge clk); endclocking
  initial begin
    ##2;
    $display("%0d", $time);
  end
endprogram

module t;
  bit clk;
  p i(clk);
  initial repeat (6) #5 clk = !clk;
endmodule
