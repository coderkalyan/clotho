// 11.4.3: all bits of the exponent count. In 8 bits 2 ** (2 ** 64) is 0, and
// 3 ** (2 ** 64) is 1, since 3 ** 64 is 1 modulo 256.
module test;
  logic [7:0]  two = 8'd2, three = 8'd3;
  logic [64:0] e = 65'h1_0000_0000_0000_0000;
  initial begin
    $display("2 ** (2 ** 64) = %h", two ** e);
    $display("3 ** (2 ** 64) = %h", three ** e);
  end
endmodule
