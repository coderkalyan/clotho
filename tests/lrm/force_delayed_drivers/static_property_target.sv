// 10.6.2, 6.21, 8.9: a static property is one variable under whichever name reaches it, and
// a delayed assignment that drives it through a handle is reestablished and evaluated again by
// a release of it, as one of a module variable is.
class C;
  static logic [7:0] s;
  static logic [3:0] n, m;
endclass

class D extends C;
  static real r;
endclass

module top;
  C c = new;
  D d = new;
  logic [7:0] b = 0;
  logic [3:0] w, x;
  real base = 0;
  assign #10 c.s = b + $time;
  assign #10 d.r = base + $time;
  assign #10 {c.n, w} = b + $time;
  assign #10 {>>{c.m, x}} = 8'(b + $time);
  initial begin
    #2  force C::s = 99; force D::r = 99; force C::n = 4'hf; force C::m = 4'hf;
    #1  release C::s; release D::r; release C::n; release C::m;    // 3: nothing delivered yet
    #1  $display("%h %g %h %h %h %h", C::s, D::r, C::n, w, C::m, x);
    #20 force C::s = 99; force D::r = 99; force C::n = 4'hf; force C::m = 4'hf;   // 24
    #5  release C::s; release D::r; release C::n; release C::m;    // 29
    #1  $display("%h %g %h %h %h %h", C::s, D::r, C::n, w, C::m, x);
    #20 $display("%h %g %h %h %h %h", C::s, D::r, C::n, w, C::m, x);
    $finish;
  end
endmodule
