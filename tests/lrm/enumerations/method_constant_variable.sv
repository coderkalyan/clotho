// 6.19.5, 11.2.1: first, last and num do not depend on the variable's value, so they are
// constant even when called on a variable.
module top;
  typedef enum {A = 4, B = 9, C = 2} e_t;
  e_t v;
  localparam e_t F = v.first();
  localparam e_t L = v.last();
  localparam int N = v.num();
  initial $display("%0d %0d %0d", F, L, N);
endmodule
