// type(expr) is the self-determined type of the expression: size without context, and signedness.
module top;
  logic [3:0] a;
  logic [7:0] b;
  logic [15:0] v = 16'hFFFE;
  int i;
  longint r;
  var type(a + b) wider;
  var type(a * a) product;
  var type(i + i) signed_sum;
  var type(i + b) unsigned_sum;
  initial begin
    $display("bits %0d %0d %0d", $bits(wider), $bits(product), $bits(signed_sum));
    signed_sum = '1;
    r = signed_sum;
    $display("signed %0d", r);
    unsigned_sum = '1;
    r = unsigned_sum;
    $display("unsigned %0d", r);
    r = type(i + i)'(v[15:0]);
    $display("cast %0d", r);
  end
endmodule
