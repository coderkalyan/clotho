// 14.16.2: no procedural continuous assignment to a variable that is a clocking
// output.
module t;
  bit clk;
  logic v;
  clocking cb @(posedge clk);
    output v;
  endclocking
  initial begin
    assign v = 1;
  end
endmodule
