// 14.12: the limit of one default clocking is per module, so a nested module may
// specify its own, which applies to it alone.
module t;
  bit clk;
  default clocking cb @(posedge clk); endclocking
  module inner;
    default clocking cbi @(negedge clk); endclocking
    initial begin
      ##2;
      $display("inner: %0d", $time);
    end
  endmodule
  inner i();
  initial repeat (6) #5 clk = !clk;
  initial begin
    ##2;
    $display("outer: %0d", $time);
  end
endmodule
