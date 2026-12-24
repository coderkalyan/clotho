// 5.7.1: '1 sets all bits of the size its context gives it; '0 is unsigned and
// makes the expression unsigned.
module test;
  logic        [3:0] zero = 4'd0;
  logic        [7:0] ones = 8'hff, r;
  logic signed [3:0] m1 = -4'sd1;
  initial begin
    r = zero + '1;
    $display("zero + '1 = %h", r);
    $display("8'hff == '1 is %b", ones == '1);
    r = m1 + '0;
    $display("m1 + '0 = %h", r);
  end
endmodule
