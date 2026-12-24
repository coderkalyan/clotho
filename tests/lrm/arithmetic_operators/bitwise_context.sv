// Table 11-21, 11.8.1, 11.8.2: bitwise operators pass size and sign to their
// operands and are signed when all operands are.
module test;
  logic        [3:0] a = 4'd15, b = 4'd1, u0 = 4'd0;
  logic        [7:0] w0 = 8'd0;
  logic signed [3:0] m1 = -4'sd1, m8 = 4'sb1000;
  logic [7:0] r;
  initial begin
    $display("(15 + 1) | 8'd0 = %h", (a + b) | w0);
    r = m1 & m1;
    $display("signed & signed = %h", r);
    r = m1 | b;
    $display("signed | unsigned = %h", r);
    r = ~u0;
    $display("~ unsigned 0 = %h", r);
    r = ~m8;
    $display("~ signed -8 = %h", r);
  end
endmodule
