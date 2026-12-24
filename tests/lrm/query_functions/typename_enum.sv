// 20.6.1 e, f: an enum shows the value of every name, and the scope that
// defines the type.
module top;
  typedef enum {A, B, C = 99} code_t;
  code_t x;
  initial $display("%s", $typename(x));
endmodule
