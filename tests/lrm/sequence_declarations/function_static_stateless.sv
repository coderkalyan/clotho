// 16.6: a function that is not automatic is allowed if it preserves no state. It may
// assign its own automatic variables and may be called by another function.
module top;
  bit clk;
  bit [3:0] v;
  int n;

  function bit odd(bit [3:0] x);
    automatic bit p = 0;
    for (int i = 0; i < 4; i++) p ^= x[i];
    return p;
  endfunction

  function automatic bit even(bit [3:0] x);
    return !odd(x);
  endfunction

  cover property (@(posedge clk) odd(v)) $display("odd parity at tick %0d", n);
  cover property (@(posedge clk) even(v)) $display("even parity at tick %0d", n);

  initial
    for (n = 1; n <= 4; n++) begin
      v = n;
      #5 clk = 1;
      #5 clk = 0;
    end
endmodule
