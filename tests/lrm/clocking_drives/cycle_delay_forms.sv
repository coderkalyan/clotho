// 14.11: the count is a number, an identifier or a parenthesized expression. A
// real expression will do if its value is an integer.
module t;
  bit clk;
  int n = 2;
  default clocking cb @(posedge clk); endclocking
  initial repeat (18) #5 clk = !clk;
  initial begin
    ##2;
    $display("number: %0d", $time);
    ##n;
    $display("identifier: %0d", $time);
    ##(n + 1) $display("expression: %0d", $time);
    ##(2.0) $display("real: %0d", $time);
  end
endmodule
