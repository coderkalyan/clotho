// 18.4: the legal counterpart of illegal_rand_tagged_union.
typedef union tagged packed { bit [3:0] a; bit [3:0] b; } tu_t;

class C;
  tu_t u;
endclass

module top;
  C p = new;
  initial $display("%0d", p.randomize());
endmodule
