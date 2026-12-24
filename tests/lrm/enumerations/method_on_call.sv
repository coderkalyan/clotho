// 6.19.5, A.8.2: a method may be called on the result of a function, which is called once.
module top;
  typedef enum {red, green, blue} color_t;
  int calls;
  function color_t pick();
    calls++;
    return green;
  endfunction
  initial begin
    $display("name %s", pick().name());
    $display("calls %0d", calls);
    $display("next %0d", pick().next(2));
    $display("calls %0d", calls);
  end
endmodule
