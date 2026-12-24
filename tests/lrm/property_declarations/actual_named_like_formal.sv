// 16.8 by 16.12: an actual named like another formal of the property is still
// the name at the instance: this checks b |-> a.
module top;
  bit clk;
  logic a, b;
  int t;
  bit [0:2] fail;

  bit [0:2] as = 3'b101;
  bit [0:2] bs = 3'b011;

  property implied(a, b);
    a |-> b;
  endproperty

  a1: assert property (@(posedge clk) implied(b, a)) else fail[t] = 1;

  initial begin
    for (t = 0; t < 3; t++) begin
      a = as[t];
      b = bs[t];
      #5 clk = 1;
      #5 clk = 0;
    end
    $display("fail %b", fail);
  end
endmodule
