// A cycle delay is not allowed in a nonblocking assignment to an ordinary variable.
module t;
  bit clk;
  logic a, b;
  default clocking cb @(posedge clk);
  endclocking
  initial a <= ##2 b;
endmodule
