// 14.14, Syntax 14-4: a global clocking has no clocking items.
module t;
  bit clk, a;
  global clocking g @(posedge clk);
    input a;
  endclocking
endmodule
