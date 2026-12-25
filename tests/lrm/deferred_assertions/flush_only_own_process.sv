// 16.4.1, 16.4.5: an assertion in a function that fails in two processes is reported twice,
// and a flush point of process 1 removes only its own report of the same assertion.
module top;
  int w, x, y, z;
  function automatic void check(int id, int m, int n);
    a1: assert #0 (m == n) else $display("process %0d fail", id);
  endfunction
  always_comb check(1, x, y);
  always_comb check(2, z, 0);
  always_comb check(2, w, 0);
  initial begin
    #1 x = 1;
    z = 1;
    w = 1;
    y <= 1;
    #1 $finish;
  end
endmodule
