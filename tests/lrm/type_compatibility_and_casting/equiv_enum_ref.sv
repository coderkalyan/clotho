// An enum is not equivalent to its base type, so it cannot be passed by reference as one.
module top;
  typedef enum int {A, B} e_t;
  e_t e;
  function automatic void bump(ref int x);
    x = x + 1;
  endfunction
  initial begin
    bump(e);
    $display("done");
  end
endmodule
