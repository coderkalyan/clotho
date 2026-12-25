// 6.20.2, 23.10.1: a defparam may replace an aggregate parameter as a whole.
package p;
  typedef struct {int w; int d;} cfg_t;
endpackage
module m;
  parameter p::cfg_t C = '{4, 1};
  parameter int P [2] = '{1, 2};
endmodule
module top;
  localparam p::cfg_t NC = '{6, 3};
  localparam int NP [2] = '{8, 9};
  m u();
  defparam u.C = NC;
  defparam u.P = NP;
  initial begin
    $display("%0d %0d", u.C.w, u.C.d);
    $display("%0d %0d", u.P[0], u.P[1]);
  end
endmodule
