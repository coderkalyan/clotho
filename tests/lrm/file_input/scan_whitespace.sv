// 21.3.4.3 a): white space in the format reads input up to the next nonwhite
// character, whatever white space either one holds, and may match nothing.
module top;
  integer code;
  logic [7:0] c;
  initial begin
    code = $sscanf("x \t\n\f y", "x %c", c); $display("run %0d %0d", code, c);
    code = $sscanf("x  y", "x\t%c", c);      $display("tab %0d %0d", code, c);
    code = $sscanf("x  y", "x\n%c", c);      $display("newline %0d %0d", code, c);
    code = $sscanf("xy", "x %c", c);         $display("none %0d %0d", code, c);
  end
endmodule
