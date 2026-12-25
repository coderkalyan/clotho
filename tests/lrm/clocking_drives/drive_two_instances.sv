// 14.16: a clockvar is a hierarchical identifier. The same clocking block in two
// interface instances has two clocks, and each drive follows its own instance.
interface bus(input logic clk);
  logic v = 0;
  clocking cb @(posedge clk);
    output v;
  endclocking
endinterface

module t;
  bit c1, c2;
  bus b1(c1);
  bus b2(c2);
  initial repeat (4) #5 c1 = !c1;
  initial repeat (4) #10 c2 = !c2;
  always @(b1.v) $display("%0d b1.v=%b", $time, b1.v);
  always @(b2.v) $display("%0d b2.v=%b", $time, b2.v);
  initial begin
    @(b1.cb);
    b1.cb.v <= ##1 1;
  end
  initial begin
    @(b2.cb);
    b2.cb.v <= ##1 1;
  end
endmodule
