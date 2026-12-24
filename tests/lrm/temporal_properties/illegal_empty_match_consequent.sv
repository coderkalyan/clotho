// 16.12.22 a: a sequence that is a consequent is used as a property.
module top;
  bit clk, a, b;
  assert property (@(posedge clk) b |-> a[*0:2]);
  initial begin
    #5 clk = 1;
    #5 $finish;
  end
endmodule
