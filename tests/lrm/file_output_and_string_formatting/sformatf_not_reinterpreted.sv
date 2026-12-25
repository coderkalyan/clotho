// The result of $sformatf is an expression, not a string literal, so $display does not
// look for format specifications in it.
module sformatf_not_reinterpreted;
  initial begin
    $display($sformatf("%0d%%d", 100));
    $display($sformatf("%0d%%h", 100), " %0d", 7);
  end
endmodule
