// 7.2.1: the first member of a packed structure is the most significant.
module t;
  struct packed {
    logic [3:0] a;
    logic [7:0] b;
    logic       c;
  } s;

  initial begin
    s = 13'b1010_01011100_1;
    $display("%b %b %b", s.a, s.b, s.c);
    s.a = 4'h3;
    s.b = 8'h81;
    s.c = 1'b0;
    $display("%b", s);
  end
endmodule
