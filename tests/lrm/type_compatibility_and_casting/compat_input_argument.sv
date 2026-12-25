// Passing an input argument is an assignment to the formal: an int cannot go to an enum.
module top;
  typedef enum {A = 3, B = 5} e_t;
  int i = 5;
  function automatic void take(e_t x);
    $display("take %0d", x);
  endfunction
  initial begin
    take(i);
  end
endmodule
