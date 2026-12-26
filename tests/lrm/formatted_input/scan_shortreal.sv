// 21.3.4.3 with 6.12: a shortreal destination holds a C float, so it receives the
// value in single precision, as an assignment of the literal does.
module scan_shortreal;
  shortreal s, assigned;
  real widened;
  integer code;
  initial begin
    assigned = 0.1;
    code = $sscanf("0.1", "%f", s);
    widened = s;
    $display("%0d", code);
    $display("same as assigned: %b", s == assigned);
    $display("same as double: %b", widened == 0.1);
  end
endmodule
