// 25.4: one external signal reaches several interface instances through an input port.
interface tick(input logic clk);
  int n;
endinterface

module counter(tick p);
  always @(posedge p.clk) p.n = p.n + 1;
endmodule

module top;
  logic clk = 0;
  tick i1(clk);
  tick i2(clk);
  counter a(.p(i1));
  counter b(.p(i2));
  initial begin
    repeat (3) begin
      #5 clk = 1;
      #5 clk = 0;
    end
    $display("%0d %0d", i1.n, i2.n);
  end
endmodule
