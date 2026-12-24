// 10.9.2, 6.19.3: a default is evaluated in the context of an assignment to each member, so an
// integer does not suit an enumeration, though it could be cast.
module top;
  typedef enum { RED, GREEN } color_t;
  struct { int n; color_t c; } s;
  initial begin
    s = '{default:0};
    $display("%0d %0d", s.n, s.c);
  end
endmodule
