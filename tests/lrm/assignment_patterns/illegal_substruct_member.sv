// 10.9.2: the named member shall be at the top level of the structure; b is only in a substructure.
module top;
  struct { int a; struct { int b; } in; } s;
  initial begin
    s = '{b:5, default:0};
    $display("%0d", s.a);
  end
endmodule
