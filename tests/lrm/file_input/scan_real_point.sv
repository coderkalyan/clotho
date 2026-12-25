// Table 21-7: the digits may contain a point anywhere. The rule of 5.7.2, a digit
// on each side of the point, is for literals only.
module top;
  integer code;
  real r;
  logic [7:0] c;
  initial begin
    code = $sscanf(".5;", "%f%c", r, c); $display("%0d %f %c", code, r, c);
    code = $sscanf("5.;", "%f%c", r, c); $display("%0d %f %c", code, r, c);
  end
endmodule
