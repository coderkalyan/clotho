// 14.12: a module's default clocking also applies in a program nested in it.
module t;
  bit clk;
  default clocking cb @(posedge clk); endclocking
  program p;
    initial begin
      ##2;
      $display("%0d", $time);
    end
  endprogram
  initial repeat (6) #5 clk = !clk;
endmodule
