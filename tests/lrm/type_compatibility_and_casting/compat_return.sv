// A return statement assigns to the result, so an int cannot be returned as an enum.
module top;
  typedef enum {A = 3, B = 5} e_t;
  function automatic e_t get(int x);
    return x;
  endfunction
  initial $display("get %0d", get(5));
endmodule
