// 18.12.1: a variable that is not an argument is a state variable: its value
// at the call is a constant to the solver, and the call does not change it.
module top;
  int a, b, ok;

  initial begin
    for (int i = 0; i < 2; i++) begin
      b = 3 + 5 * i;
      ok = std::randomize(a) with { a == b + 1; };
      $display("ok=%0d a=%0d b=%0d", ok, a, b);
    end
    ok = std::randomize(a) with { a == 1; a == b; };
    $display("ok=%0d b=%0d", ok, b);
  end
endmodule
