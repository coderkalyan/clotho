// An argument that is an expression or a function call is evaluated at the end of the step.
// There is no $finish: the last time step has a Postponed region too when the events run out.
module top;
  int a, b;
  logic [7:0] v;

  function int f(input int x);
    return x + 100 * b;
  endfunction

  initial begin
    a = 1;
    b = 2;
    v = 8'h12;
    $strobe("sum=%0d part=%h call=%0d", a + b, v[7:4], f(a));
    a <= 10;
    b <= 20;
    v <= 8'h34;
  end
endmodule
