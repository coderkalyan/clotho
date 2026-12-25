// An enum converts to an integral type without a cast wherever a value is assigned.
module sub(input var int p);
endmodule
module top;
  typedef enum {A = 3, B = 5} e_t;
  e_t e = B;
  int i;
  sub u(e);
  function automatic int widen(int x);
    return x;
  endfunction
  function automatic int result(e_t x);
    return x;
  endfunction
  function automatic void give(output e_t x);
    x = A;
  endfunction
  initial begin
    i = e;
    $display("assignment %0d", i);
    $display("input %0d", widen(e));
    $display("return %0d", result(e));
    give(i);
    $display("output %0d", i);
    #1 $display("port %0d", u.p);
  end
endmodule
