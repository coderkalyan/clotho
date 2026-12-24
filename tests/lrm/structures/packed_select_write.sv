// 7.2.1: a part-select of a packed structure can be written, and may cover
// parts of two members.
module t;
  struct packed {
    logic [3:0] a;
    logic [7:0] b;
    logic [3:0] c;
  } s;

  initial begin
    s = 16'h0000;
    s[13:10] = 4'b1111;
    s[0] = 1'b1;
    $display("%b %b %b", s.a, s.b, s.c);
  end
endmodule
