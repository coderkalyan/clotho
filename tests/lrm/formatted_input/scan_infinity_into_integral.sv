// 21.3.4.3 with 6.12.1: a number too large for a real is infinite before it is
// stored. Infinity has no nearest integer, so an integral variable receives x, which
// a 2-state one holds as 0. The item counts as assigned.
module scan_infinity_into_integral;
  logic [7:0] v;
  longint i;
  integer code;
  initial begin
    v = 7;
    code = $sscanf("1e400", "%f", v);
    $display("4-state: %0d %b", code, v);
    i = 7;
    code = $sscanf("1e400", "%f", i);
    $display("2-state: %0d %0d", code, i);
  end
endmodule
