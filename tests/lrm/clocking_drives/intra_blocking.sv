// 14.11: no cycle delay inside a blocking assignment.
module t;
  bit clk;
  int a, b;
  default clocking cb @(posedge clk); endclocking
  initial begin
    a = ##1 b;
  end
endmodule
