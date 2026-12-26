// 21.6: if the matching plusarg has no remaining string, the value stored is zero
// and the function still returns a nonzero integer. The 4-state variable tells zero
// from the 'bx of an illegal remainder, which a real cannot.
module plusargs_no_remainder;
  real a;
  logic [7:0] v;
  integer code;
  initial begin
    a = 8.25;
    code = $value$plusargs("FREQ=%f", a);
    $display("real: %b %f", code != 0, a);
    v = 7;
    code = $value$plusargs("FREQ=%f", v);
    $display("4-state: %b %b", code != 0, v);
  end
endmodule
