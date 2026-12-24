// 14.12: the scope of a default clocking excludes instantiated modules.
module child;
  initial begin
    ##1;
    $display("child");
  end
endmodule

module t;
  bit clk;
  default clocking cb @(posedge clk); endclocking
  child c();
  initial #5 clk = 1;
endmodule
