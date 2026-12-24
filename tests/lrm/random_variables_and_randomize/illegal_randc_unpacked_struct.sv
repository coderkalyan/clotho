typedef struct { rand bit [3:0] a; } us_t;

class C;
  randc us_t s;
endclass

module top;
  C p = new;
endmodule
