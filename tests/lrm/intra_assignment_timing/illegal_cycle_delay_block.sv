// A cycle delay is not allowed inside a blocking assignment.
module t;
  bit clk;
  logic a, b;
  default clocking cb @(posedge clk);
  endclocking
  initial a = ##2 b;
endmodule
