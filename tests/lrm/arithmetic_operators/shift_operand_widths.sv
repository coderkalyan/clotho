// Table 11-21, 11.6.2: the left operand of a shift is context-determined; the
// right one is self-determined and gives the result neither size nor sign.
module test;
  logic [15:0] a = 16'hffff, b = 16'h0001, r;
  logic [1:0]  n3 = 2'd3, n1 = 2'd1;
  logic [3:0]  four = 4'd1;
  logic [7:0]  one = 8'd1, two = 8'd2, r8;
  logic signed [3:0] m8 = -4'sd8;
  initial begin
    r = (a + b) >> 1;
    $display("(a + b) >> 1 = %h", r);
    r = (a + b + 17'd0) >> 1;
    $display("(a + b + 17'd0) >> 1 = %h", r);
    $display("1 << (3 + 1) = %h", one << (n3 + n1));
    $display("4 bits << 8 bits = %b", four << two);
    r8 = m8 >>> n1;
    $display("-8 >>> 1 = %h", r8);
  end
endmodule
