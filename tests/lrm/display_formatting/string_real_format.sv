// A string has no implicit conversion to real, so %f cannot take it.
module top;
  string s = "1.5";
  initial begin
    $display("%f", s);
  end
endmodule
