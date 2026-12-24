// 11.4.3, 11.8.1: the sign of the exponent is its own, not that of the base.
module test;
  logic        [15:0] ubase = 16'd3;
  logic signed [15:0] sbase = 16'sd2;
  logic signed [2:0]  sexp = -3'sd1;
  logic        [2:0]  uexp = 3'b111, uone = 3'd1;
  initial begin
    $display("unsigned base, exponent -1: %0d", ubase ** sexp);
    $display("signed base, exponent 7: %0d", sbase ** uexp);
    $display("signed base, exponent -3'd1: %0d", sbase ** -uone);
  end
endmodule
