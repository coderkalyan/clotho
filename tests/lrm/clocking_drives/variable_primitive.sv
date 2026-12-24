// 14.16.2: no primitive writes a variable that is a clocking output.
module t;
  bit clk;
  bit one = 1;
  logic v;
  clocking cb @(posedge clk);
    output v;
  endclocking
  buf (v, one);
endmodule
