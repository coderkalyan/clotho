// 7.2.1, 11.5.1: a select of a member uses the range the member was declared
// with, whether ascending or not ending at 0.
module t;
  struct packed {
    logic [0:7] up;
    logic [8:1] off;
  } s;

  initial begin
    s = 16'b10100000_01000000;
    $display("%b %b %b", s.up[0], s.up[1], s.up[0:2]);
    $display("%b %b %b", s.off[8], s.off[7], s.off[8:6]);
    s.up[7] = 1'b1;
    s.off[2:1] = 2'b01;
    $display("%b", s);
  end
endmodule
