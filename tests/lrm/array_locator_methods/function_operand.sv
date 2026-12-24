// The array can be the result of a function, which is called once (7.12, 13.4.1).
module top;
  typedef int list_t[$];
  int calls;
  int n;

  function list_t make();
    calls++;
    return '{4, 9, 6};
  endfunction

  initial begin
    n = make().find(x) with (x > 5).size();
    $display("found %0d", n);
    $display("calls %0d", calls);
  end
endmodule
