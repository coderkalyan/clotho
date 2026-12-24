// 16.8: names in the body are resolved at the declaration, names in an actual at the instance.
module top;
  bit clk;
  bit b;
  int n;
  bit [1:6] ta = 6'b100110;
  bit [1:6] tb = 6'b011001;

  sequence s(x);
    x ##1 b;
  endsequence

  if (1) begin : g
    bit b;
    // g.b ##1 top.b
    cover property (@(posedge clk) s(b)) $display("match at tick %0d", n);
  end

  initial
    for (n = 1; n <= 6; n++) begin
      g.b = ta[n];
      b = tb[n];
      #5 clk = 1;
      #5 clk = 0;
    end
endmodule
