// 11.4.3, Table 11-4: a negative exponent gives 0 unless the base is 1, which
// gives 1, or -1, which gives -1 for an odd and 1 for an even exponent. An
// unsigned base of all ones is not -1.
module test;
  logic signed [7:0] p2 = 8'sd2, m2 = -8'sd2, p1 = 8'sd1, m1 = -8'sd1;
  logic        [7:0] u255 = 8'hff;
  logic signed [2:0] m4 = 3'sb100;
  initial begin
    $display("2 ** -1 = %0d", p2 ** m1);
    $display("-2 ** -1 = %0d", m2 ** m1);
    $display("1 ** -2 = %0d", p1 ** m2);
    $display("-1 ** -1 = %0d", m1 ** m1);
    $display("-1 ** -2 = %0d", m1 ** m2);
    $display("unsigned 255 ** -1 = %0d", u255 ** m1);
    $display("2 ** 3-bit -4 = %0d", p2 ** m4);
  end
endmodule
