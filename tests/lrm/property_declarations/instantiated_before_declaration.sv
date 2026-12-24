// 16.12: a property may be instantiated before its declaration, by an assertion
// or by another property.
module top;
  bit clk;
  logic a;
  int t;
  bit [0:2] fail;

  bit [0:2] as = 3'b101;

  a1: assert property (@(posedge clk) first(a)) else fail[t] = 1;

  property first(x);
    second(x);
  endproperty

  property second(x);
    x;
  endproperty

  initial begin
    for (t = 0; t < 3; t++) begin
      a = as[t];
      #5 clk = 1;
      #5 clk = 0;
    end
    $display("fail %b", fail);
  end
endmodule
