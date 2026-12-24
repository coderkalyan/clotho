// 6.20.2: a member of a structure parameter cannot be assigned.
module t;
  typedef struct { int w; int d; } cfg_t;
  localparam cfg_t C = '{1, 2};
  initial C.w = 3;
endmodule
