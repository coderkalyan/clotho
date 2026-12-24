// 28.3.6: the split does not depend on the width of the vector. The part for u[6] is
// bits 69:60 and the part for u[12] is bits 129:120.
module top;
  logic [129:0] d;
  wire [129:0] y;
  invert u[12:0](d, y);
  initial begin
    for (int i = 0; i < 13; i++) d[i*10 +: 10] = 10'(i * 73 + 5);
    #1;
    $display("u[6]: %h", u[6].a);
    $display("u[12]: %h", u[12].a);
    $display("outputs: %b", y === ~d);
  end
endmodule

module invert(input logic [9:0] a, output logic [9:0] y);
  assign y = ~a;
endmodule
