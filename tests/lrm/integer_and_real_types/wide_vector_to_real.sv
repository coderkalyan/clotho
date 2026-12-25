// 6.12.1: a vector wider than 64 bits converts to a real with all its bits and
// its sign, and with x bits as 0. 2**70 as a double has the biased exponent 'h445.
module top;
  logic        [99:0] u;
  logic signed [99:0] s;
  real                r;
  initial begin
    u = '0;
    u[70] = 1'b1;
    r = u;
    $display("2**70 %h", $realtobits(r));
    u[80] = 1'bx;
    r = u;
    $display("with x %h", $realtobits(r));
    s = '1;
    r = s;
    $display("negative %.1f", r);
  end
endmodule
