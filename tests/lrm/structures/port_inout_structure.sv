// 23.3.3, 6.7.1: a net structure passes through an inout port; each side can
// drive one member and see the member the other side drives.
typedef struct {
  logic [3:0] a;
  logic [3:0] b;
} st;

module sub (inout wire st io, output logic [3:0] seen);
  assign io.a = 4'h5;
  assign seen = io.b;
endmodule

module t;
  wire st w;
  logic [3:0] seen;
  sub u (.io(w), .seen(seen));

  assign w.b = 4'h3;

  initial #1 $display("%h %h %h", w.a, w.b, seen);
endmodule
