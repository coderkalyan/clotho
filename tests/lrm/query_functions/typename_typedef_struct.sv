// 20.6.1 a: a typedef of a struct typedef is resolved to the first one.
module top;
  typedef struct {int x;} pair_t;
  typedef pair_t pair_again;
  pair_t     a;
  pair_again b;
  initial $display("same name %b", $typename(a) == $typename(b));
endmodule
