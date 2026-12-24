// 14.12: the scope of a default clocking is the whole module that contains it,
// including the text before it. The default needs no name (Syntax 14-3).
module t;
  bit clk;
  initial repeat (6) #5 clk = !clk;
  initial begin
    ##2;
    $display("%0d", $time);
  end
  default clocking @(posedge clk); endclocking
endmodule
