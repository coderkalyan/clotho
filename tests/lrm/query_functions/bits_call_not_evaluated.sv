// 20.6.2: $bits does not evaluate its operand, so the functions are not called.
module top;
  typedef int row_t[3];
  int calls = 0;
  function automatic logic [11:0] f();
    calls++;
    return 0;
  endfunction
  function automatic row_t g();
    row_t r;
    calls++;
    return r;
  endfunction
  initial begin
    $display("vector result %0d", $bits(f()));
    $display("array result %0d", $bits(g()));
    $display("calls %0d", calls);
  end
endmodule
