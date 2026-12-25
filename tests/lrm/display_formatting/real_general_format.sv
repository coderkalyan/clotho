// %g follows C: its precision counts significant digits, and the exponent, not
// the length of the output, decides the form.
module top;
  initial begin
    $display("precision [%10.3g]", 3.14159);
    $display("form %g %g", 0.0001, 100000.0);
  end
endmodule
