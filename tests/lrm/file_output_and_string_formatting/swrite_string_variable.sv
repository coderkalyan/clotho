// Unlike $sformat, $swrite does not take a format from a string variable: the variable
// is an argument like any other and is written as it is.
module swrite_string_variable;
  string s, v;

  initial begin
    v = "%0d";
    $swrite(s, v, 8'd5);
    $display("[%s]", s);
  end
endmodule
