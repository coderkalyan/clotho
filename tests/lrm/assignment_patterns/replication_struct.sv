// 10.9.2, 5.10: a replication can set the values for the exact number of members of a structure,
// in an assignment and in a declaration.
module top;
  struct { int a; int b; int c; int d; } s;
  struct { int X, Y, Z; } XYZ = '{3{1}};
  initial begin
    s = '{2{7, 8}};
    $display("assigned: %0d %0d %0d %0d", s.a, s.b, s.c, s.d);
    $display("declared: %0d %0d %0d", XYZ.X, XYZ.Y, XYZ.Z);
  end
endmodule
