// 6.5: a continuous assignment to a whole structure covers each member, so none
// can be assigned in a procedure as well.
module t;
  typedef struct { byte a; byte b; } st;
  st r, s;
  assign s = r; initial s.b = 8'h02;
endmodule
