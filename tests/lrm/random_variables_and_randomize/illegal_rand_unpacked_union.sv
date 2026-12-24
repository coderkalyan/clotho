typedef union { int i; bit [31:0] b; } uu_t;

class C;
  rand uu_t u;
endclass

module top;
  C p = new;
endmodule
