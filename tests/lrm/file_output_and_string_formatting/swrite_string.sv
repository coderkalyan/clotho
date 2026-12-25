// $swrite replaces the contents of the variable, adds no newline, and takes format
// specifications in every string literal.
module swrite_string;
  string s;

  initial begin
    s = "a longer previous value";
    $swrite(s, "a=%0d", 1, " b=%0d", 2);
    $display("[%s]", s);
    $swrite(s, "c");
    $display("[%s]", s);
  end
endmodule
