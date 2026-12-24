// Syntax 16-16: the semicolon after the body, the name after endproperty and
// the parentheses of an empty argument list are optional.
module top;
  bit clk;
  logic a;
  int t;
  bit [0:2] fail0, fail1;

  bit [0:2] as = 3'b101;

  property p0();
    a
  endproperty : p0

  property p1;
    a;
  endproperty

  a0: assert property (@(posedge clk) p0) else fail0[t] = 1;
  a1: assert property (@(posedge clk) p1()) else fail1[t] = 1;

  initial begin
    for (t = 0; t < 3; t++) begin
      a = as[t];
      #5 clk = 1;
      #5 clk = 0;
    end
    $display("p0 fail %b", fail0);
    $display("p1 fail %b", fail1);
  end
endmodule
