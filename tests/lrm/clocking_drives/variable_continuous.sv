// 14.16.2: no continuous assignment to a variable that is a clocking output.
module t;
  bit clk;
  logic v;
  clocking cb @(posedge clk);
    output v;
  endclocking
  assign v = 1;
endmodule
