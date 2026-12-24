// 7.2.2: default member values are ignored for a net of a built-in net type, so
// an undriven member is z.
module t;
  typedef struct {
    logic [3:0] a = 5;
    logic [3:0] b = 6;
  } st;
  wire st w;
  st v;

  assign w.b = 4'h3;

  initial #1 $display("%b %b %b %b", w.a, w.b, v.a, v.b);
endmodule
