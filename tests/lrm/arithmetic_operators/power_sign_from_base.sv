// 11.8.1: the exponent is self-determined, so only the base decides whether
// the result is signed, and with it how the base is extended.
module test;
  logic signed [3:0] sbase = -4'sd2;
  logic        [3:0] ubase = 4'he;
  logic        [1:0] uexp = 2'd1;
  logic signed [1:0] sexp = 2'sd1;
  logic [15:0] r;
  initial begin
    r = sbase ** uexp;
    $display("signed base, unsigned exponent: %h", r);
    r = ubase ** sexp;
    $display("unsigned base, signed exponent: %h", r);
  end
endmodule
