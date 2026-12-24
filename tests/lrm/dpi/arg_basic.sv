// 35.5.6: basic types as formal arguments of imported and exported functions.
module t;
  import "DPI-C" function void imp_ints(input byte a, input shortint b, input int c, output longint d);
  import "DPI-C" function void imp_vars(input time a, inout integer b, output real c);
  import "DPI-C" function void imp_bits(input bit a, output logic b);

  export "DPI-C" function exp_ints;
  export "DPI-C" function exp_vars;
  export "DPI-C" function exp_bits;

  function void exp_ints(input byte a, input shortint b, input int c, output longint d);
    d = a + b + c;
  endfunction
  function void exp_vars(input time a, inout integer b, output real c);
    $display("in a=%0d b=%0d", a, b);
    b = b + 1;
    c = 0.5;
  endfunction
  function void exp_bits(input bit a, output logic b);
    b = a ? 1'bz : 1'b0;
  endfunction

  longint sum;
  integer n = 4;
  real r;
  logic l;
  initial begin
    exp_ints(-1, -2, -3, sum);
    $display("sum=%0d", sum);
    exp_vars(64'd5, n, r);
    $display("n=%0d r=%0.1f", n, r);
    exp_bits(1'b1, l);
    $display("l=%b", l);
  end
endmodule
