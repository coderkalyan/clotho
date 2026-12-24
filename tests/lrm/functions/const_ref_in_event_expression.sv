// 13.4: a function with a const ref argument may be called in an event expression,
// which waits for a change of the result.
module top;
  int v;

  function automatic int f(const ref int a);
    return a / 4;
  endfunction

  initial @(f(v)) $display("%0d", v);

  initial begin
    #1 v = 1;
    #1 v = 4;
  end
endmodule
