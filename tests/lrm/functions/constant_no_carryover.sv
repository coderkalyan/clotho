// 13.4.3: a constant function call changes the static variables neither for other
// constant calls nor for the simulation.
module top;
  function int f();
    static int n = 5;
    n++;
    return n;
  endfunction

  localparam int A = f();
  localparam int B = f();

  initial begin
    $display("%0d %0d", A, B);
    $display("%0d", f());
    $display("%0d", f());
  end
endmodule
