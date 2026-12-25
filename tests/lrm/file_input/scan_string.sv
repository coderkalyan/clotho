// Table 21-7: %s skips leading white space and reads up to the next white space.
module top;
  integer code;
  string a, b;
  initial begin
    code = $sscanf(" \n ab,1%\tc-d\n", "%s%s", a, b);
    $display("%0d [%s] [%s]", code, a, b);
  end
endmodule
