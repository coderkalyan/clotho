// 21.3.4.3: with the assignment suppression character * the field is read, but it
// takes no argument and is not counted as assigned. A suppressed %s is therefore no
// use of the real that belongs to the next conversion.
module scan_suppressed;
  real a;
  integer code;
  initial begin
    code = $sscanf("1.5 2.5", "%*f %f", a);
    $display("%0d %f", code, a);
    code = $sscanf("3.14159", "%*4f%f", a);
    $display("with width: %0d %f", code, a);
    code = $sscanf("abc 3.5", "%*s %f", a);
    $display("string: %0d %f", code, a);
  end
endmodule
