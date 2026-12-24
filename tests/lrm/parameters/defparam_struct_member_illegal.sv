// 6.20.2: a member of a structure parameter may not be overridden separately.
package p;
  typedef struct {int w; int d;} cfg_t;
endpackage
module m;
  parameter p::cfg_t C = '{4, 1};
endmodule
module top;
  m u();
  defparam u.C.w = 6;
endmodule
