// 21.3.4.3 with 6.12: %f converts to a real, which is then stored in the shortreal
// as by assignment. This number is just above 1 + 2**-24; as a real it is exactly
// 1 + 2**-24, halfway between two shortreal values, and rounds to 1.0. Rounding the
// text to a shortreal directly would give 3f800001.
module scan_shortreal_through_real;
  shortreal s;
  integer code;
  initial begin
    code = $sscanf("1.00000005960464477540", "%f", s);
    $display("%0d %h", code, $shortrealtobits(s));
  end
endmodule
