// 21.3.4.3 with 6.12.1: a number too large for a real is infinite before it is
// stored; an integral variable then receives 0, and the item counts as assigned.
module scan_infinity_into_integral;
  longint i;
  integer code;
  initial begin
    i = 7;
    code = $sscanf("1e400", "%f", i);
    $display("%0d %0d", code, i);
  end
endmodule
