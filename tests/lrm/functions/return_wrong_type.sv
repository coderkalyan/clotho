// 12.8: the expression of a return shall have the correct type; an unpacked
// structure is not assignment compatible with int.
module top;
  typedef struct { int a; int b; } pair_t;
  pair_t p;

  function int f();
    return p;
  endfunction

  initial $display("done");
endmodule
