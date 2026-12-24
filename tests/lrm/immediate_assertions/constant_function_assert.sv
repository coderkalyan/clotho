// 16.3, 13.4.3: an assertion in a constant function chooses its action at elaboration, and one that
// passes needs no action.
module top;
  function automatic int pick(int v);
    assert (v > 3) pick = 1; else pick = 2;
  endfunction
  function automatic int positive(int n);
    assert (n > 0);
    return n;
  endfunction
  localparam int A = pick(5);
  localparam int B = pick(1);
  localparam int P = positive(7);
  initial begin
    $display("pass statement: %0d", A);
    $display("fail statement: %0d", B);
    $display("no statement: %0d", P);
  end
endmodule
