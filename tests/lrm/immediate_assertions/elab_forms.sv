// 20.10.1: elaboration severity tasks take the run-time syntax, with constant expressions and constant
// function calls as arguments. The block is not selected, so none is executed.
module top;
  parameter int N = 4;
  localparam string S = "abc";
  function automatic int twice(int x);
    return 2 * x;
  endfunction
  if (N > 100) begin : g
    $info;
    $info();
    $info("N is %0d", N);
    $warning;
    $warning();
    $warning("%s %0d", S, twice(N) + 1);
    $error;
    $error();
    $error("%0d in %m", $clog2(N));
    $fatal;
    $fatal(0);
    $fatal(2, "N is %0d", N);
  end
  initial $display("simulated");
endmodule
