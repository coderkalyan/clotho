// 10.9.2: a member key sets only the top-level member, not one of the same name in a substructure.
module top;
  struct { struct { int x; int y; } in; int x; } s;
  initial begin
    s = '{x:5, default:1};
    $display("in.x=%0d in.y=%0d x=%0d", s.in.x, s.in.y, s.x);
  end
endmodule
