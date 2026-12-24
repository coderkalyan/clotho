// 21.3.4.3: the result is the number of items assigned, 0 after an early
// matching failure, and -1 if the input ends before any failure or conversion. A
// suppressed conversion is a conversion.
module top;
  integer code, a, b;
  initial begin
    code = $sscanf("", "%d", a);          $display("empty %0d", code);
    code = $sscanf(" \n ", "%d", a);      $display("white space %0d", code);
    code = $sscanf("ab", "abc%d", a);     $display("ends in literal %0d", code);
    code = $sscanf("abc", "%d", a);       $display("no match %0d", code);
    code = $sscanf("5", "%*d%d", a);      $display("ends after suppressed %0d", code);
    code = $sscanf("5", "%d %d", a, b);   $display("ends after one %0d", code);
    code = $sscanf("5 q", "%d %d", a, b); $display("fails after one %0d", code);
  end
endmodule
