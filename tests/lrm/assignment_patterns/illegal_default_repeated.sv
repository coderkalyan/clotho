// 10.9.2: a pattern has at most one default; only type keys can be repeated.
module top;
  struct { int x; int y; } s;
  initial begin
    s = '{default:1, default:2};
    $display("%0d %0d", s.x, s.y);
  end
endmodule
