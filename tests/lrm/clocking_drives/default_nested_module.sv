// 14.12: a default clocking also applies inside nested modules.
module t;
  bit clk;
  default clocking cb @(posedge clk); endclocking
  module inner;
    initial begin
      ##2;
      $display("%0d", $time);
    end
  endmodule
  inner i();
  initial repeat (6) #5 clk = !clk;
endmodule
