// The legal counterpart of string_integer_format.
module top;
  string s = "21";
  initial begin
    $display("%0d", s.atoi());
  end
endmodule
