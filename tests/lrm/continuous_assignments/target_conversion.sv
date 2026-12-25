// The value is converted to the target's type: x and z become 0 in a 2-state variable,
// also when several assignments drive parts of it, and a signed value is sign-extended.
module top;
  logic [3:0] a, lo, hi;
  logic c;
  bit [7:0] b, f;
  logic signed [3:0] n;
  int i;
  assign b[3:0] = a;
  assign b[6] = c;
  assign f[3:0] = lo;
  assign f[7:4] = hi;
  assign i = n;
  initial begin
    a = 4'b1x0z; c = 1'b1; lo = 4'b0x01; hi = 4'b1010; n = -4'sd3;
    #1;
    $display("2-state, some bits driven  %b", b);
    $display("2-state, all bits driven   %b", f);
    $display("signed                     %0d", i);
  end
endmodule
