// 16.8: a default is resolved in the scope that contains the declaration.
module top;
  bit clk;
  bit a, b;
  int n;
  bit [1:6] ta = 6'b100110;
  bit [1:6] tb = 6'b011001;
  bit [1:6] tc = 6'b000010;
  bit [1:6] instance_hit, formal_hit;

  sequence s(x, y = b);
    x ##1 y;
  endsequence

  // The default is top.b, not the formal b.
  sequence t(b, y = b);
    b ##1 y;
  endsequence

  if (1) begin : g
    bit b;
    // The default is top.b, not g.b.
    cover property (@(posedge clk) s(a)) instance_hit[n] = 1;
  end

  cover property (@(posedge clk) t(a)) formal_hit[n] = 1;

  initial begin
    for (n = 1; n <= 6; n++) begin
      a = ta[n];
      b = tb[n];
      g.b = tc[n];
      #5 clk = 1;
      #5 clk = 0;
    end
    $display("same name at the instance: %b", instance_hit);
    $display("same name as a formal:     %b", formal_hit);
  end
endmodule
