// 21.3.4.3 with 6.12.1: an integer conversion into a shortreal converts the full
// integer to the nearest shortreal. This one is 2**60 + 2**36 + 1, just above halfway
// between the shortreal values 2**60 (5d800000) and 2**60 + 2**37 (5d800001).
// Rounding it to a real first would lose the 1 and then give 5d800000.
module scan_integer_rounded_once;
  shortreal s;
  integer code;
  initial begin
    code = $sscanf("1000001000000001", "%h", s);
    $display("%0d %h", code, $shortrealtobits(s));
  end
endmodule
