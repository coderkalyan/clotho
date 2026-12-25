// 18.4: the legal counterpart of illegal_rand_unpacked_union.
typedef union { int i; bit [31:0] b; } uu_t;

class C;
  uu_t u;
endclass

module top;
  C p = new;
  initial $display("%0d", p.randomize());
endmodule
