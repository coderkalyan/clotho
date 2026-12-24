typedef union tagged packed { bit [3:0] a; bit [3:0] b; } tu_t;

class C;
  rand tu_t u;
endclass

module top;
  C p = new;
endmodule
