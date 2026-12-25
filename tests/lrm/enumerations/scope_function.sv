// 6.19, 23.9: an enumeration may be declared in a function; its members are local to it.
module top;
  enum {A = 1, B} v;
  function automatic int f();
    typedef enum {A = 20, D} local_t;
    local_t w;
    w = D;
    return A + w;
  endfunction
  initial $display("%0d %0d", f(), A);
endmodule
