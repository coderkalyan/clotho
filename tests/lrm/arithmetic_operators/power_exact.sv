// 11.4.3, 11.6.1: an integral power is exact in the bits of its size: more
// than a real can hold, more than 64 or 128, or the low bits of a larger value.
module test;
  logic [63:0]  a = 64'd3;
  logic [127:0] b = 128'd5;
  logic [199:0] d = 200'h1_0000_0000_0000_0001;
  bit   [199:0] h = 200'd1;
  logic [7:0]   c = 8'd3, e3 = 8'd3, e40 = 8'd40, e30 = 8'd30, e200 = 8'd200;
  initial begin
    h[150] = 1'b1;
    $display("3 ** 40 in 64 bits = %0d", a ** e40);
    $display("5 ** 30 in 128 bits = %0d", b ** e30);
    $display("(2**64 + 1) ** 3 in 200 bits = %h", d ** e3);
    $display("(2**150 + 1) ** 3 in 200 bits = %h", h ** e3);
    $display("3 ** 200 in 8 bits = %h", c ** e200);
  end
endmodule
