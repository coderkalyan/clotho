// 7.8.7: a nonexistent element is allocated when it, or a member of it, is passed by
// reference, even if the subroutine never writes it. const ref counts (13.5.2).
module top;
  typedef struct {
    int x = 1, y = 2;
  } xy_t;
  int a[int], c[int];
  int d[int] = '{default: 5};
  xy_t b[int];
  int v;
  function automatic int peek(ref int r);
    return r;
  endfunction
  function automatic int peek_const(const ref int r);
    return r;
  endfunction
  function automatic void set(ref int r);
    r = 5;
  endfunction
  initial begin
    v = peek(a[1]);
    $display("ref %0d exists %0d", v, a.exists(1));
    v = peek(d[2]);
    $display("user default %0d exists %0d", v, d.exists(2));
    v = peek_const(c[1]);
    $display("const ref %0d exists %0d", v, c.exists(1));
    set(b[2].x);
    $display("member %0d %0d num %0d", b[2].x, b[2].y, b.num());
  end
endmodule
