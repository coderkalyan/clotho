// 10.9.2: default applies to members of nested structures and to elements of member arrays.
module top;
  struct { int a; struct { int b; int c; } in; int d [2]; } s;
  initial begin
    s = '{default:10};
    $display("a=%0d in=%0d,%0d d=%0d,%0d", s.a, s.in.b, s.in.c, s.d[0], s.d[1]);
  end
endmodule
