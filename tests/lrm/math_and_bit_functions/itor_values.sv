// 20.5, 6.12.1: $itor returns the real value of its integer argument, whose own
// sign and width decide that value; it is not converted to integer first.
module top;
  int i;
  logic signed [3:0] s;
  logic [3:0] u;
  logic [31:0] w;
  logic [63:0] d;
  initial begin
    i = 7;
    $display("real quotient %0.3f", $itor(i) / 2);
    i = -5;
    $display("negative %0.3f", $itor(i));
    s = 4'b1000;
    $display("narrow signed %0.3f", $itor(s));
    u = 4'b1000;
    $display("narrow unsigned %0.3f", $itor(u));
    w = 32'hffffffff;
    $display("32-bit unsigned %0.3f", $itor(w));
    d = 64'h0000010000000000;
    $display("64-bit %0.3f", $itor(d));
  end
endmodule
