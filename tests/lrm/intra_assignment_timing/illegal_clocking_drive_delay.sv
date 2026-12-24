// A clocking drive takes no intra-assignment delay but a cycle delay.
module t;
  bit clk;
  logic d, r;
  default clocking cb @(posedge clk);
    output d;
  endclocking
  initial cb.d <= #4 r;
endmodule
