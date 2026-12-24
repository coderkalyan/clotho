// 14.16.2: no force of a variable that is a clocking output.
module t;
  bit clk;
  logic v;
  clocking cb @(posedge clk);
    output v;
  endclocking
  initial begin
    force v = 1;
  end
endmodule
