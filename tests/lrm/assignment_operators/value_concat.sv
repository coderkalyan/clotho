// 11.3.6: with a concatenation on the left the value is unsigned and as wide as the concatenation.
module top;
  logic signed [3:0] hi, lo;
  logic c;
  logic [7:0] a;
  int y;
  initial begin
    y = ({hi, lo} = 12'habc);
    $display("= y=%0d hi=%h lo=%h", y, hi, lo);
    c = 0;
    a = 8'hff;
    y = {c, a}++;
    $display("postfix y=%0d c=%b a=%h", y, c, a);
    y = ++{c, a};
    $display("prefix y=%0d c=%b a=%h", y, c, a);
    hi = 4'h8;
    lo = 4'h1;
    y = ({hi, lo} >>>= 1);
    $display(">>>= y=%0d hi=%h lo=%h", y, hi, lo);
  end
endmodule
