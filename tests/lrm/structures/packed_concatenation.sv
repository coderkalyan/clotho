// 7.2.1: a packed structure is a vector in a concatenation, and it and its
// members can stand in one that is assigned to.
module t;
  struct packed {
    logic [3:0] a;
    logic [7:0] b;
  } s;
  logic [15:0] v;

  initial begin
    s = 12'hABC;
    v = {s, 4'h1};
    $display("%h", v);
    {s.b, s.a} = 12'h123;
    $display("%h", s);
    {v[3:0], s} = 16'h9456;
    $display("%h %h", v, s);
  end
endmodule
