// A string has no implicit conversion to an integral type, so %d cannot take it.
module top;
  string s = "21";
  initial begin
    $display("%0d", s);
  end
endmodule
