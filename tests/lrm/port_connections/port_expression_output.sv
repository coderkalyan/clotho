// 23.2.2.2, 4.9.6: an output port's expression is a source, so it may be a sum.
// Its type is self-determined, so the carry is lost although the net outside has
// room for it.
module child(input [3:0] a, input [3:0] b, output .p(a + b));
endmodule

module top;
  logic [3:0] a = 4'd9, b = 4'd8;
  wire [4:0] w;
  child c(.a(a), .b(b), .p(w));

  initial begin
    #1 $display("9 + 8: %0d", w);
    b = 4'd2;
    #1 $display("9 + 2: %0d", w);
  end
endmodule
