// 10.9.2: type and default keys both apply inside an unmatched substructure, and a type key does so
// without a default too.
module top;
  struct { byte k; struct { int b; byte c; } in; } s;
  struct { int a; struct { int b; int c; } in; } t;
  initial begin
    s = '{int:3, default:1};
    $display("with default: %0d %0d %0d", s.k, s.in.b, s.in.c);
    t = '{int:4};
    $display("without default: %0d %0d %0d", t.a, t.in.b, t.in.c);
  end
endmodule
