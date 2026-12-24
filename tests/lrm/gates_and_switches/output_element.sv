// 28.3, 4.9.6: an output terminal can be an element of an unpacked array of nets; the other
// elements stay undriven.
module top;
  logic a;
  wire u [1:0];
  buf g1 (u[1], a);
  initial begin
    a = 1'b1;
    #1 $display("a=%b element %b, other %b", a, u[1], u[0]);
    a = 1'b0;
    #1 $display("a=%b element %b, other %b", a, u[1], u[0]);
  end
endmodule
