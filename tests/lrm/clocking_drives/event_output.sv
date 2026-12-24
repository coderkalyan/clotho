// 14.15: @ can denote a clocking input or inout, not an output, whose value
// cannot be read (14.3).
module t;
  bit clk;
  logic q;
  clocking cb @(posedge clk);
    output q;
  endclocking
  initial begin
    @(cb.q);
    $display("changed");
  end
endmodule
