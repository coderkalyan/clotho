// 20.6.2: $bits does not evaluate its argument, so a function that returns an unpacked struct is not called.
module top;
  typedef struct {
    byte a;
    shortint b;
  } rec_t;
  int calls = 0;
  function automatic rec_t make();
    rec_t r;
    calls++;
    return r;
  endfunction
  initial begin
    $display("bits %0d", $bits(make()));
    $display("calls %0d", calls);
  end
endmodule
