// 11.5.3, 9.2.2.2.1: a field select of a static prefix is a static prefix, so
// that of s.a[i] is s.a and a change of s.b does not wake the block.
module t;
  struct {
    logic [7:0] a;
    logic [7:0] b;
  } s;
  int   i = 0;
  logic y;
  int   runs;
  int   prior;
  always_comb begin
    y = s.a[i];
    runs = runs + 1;
  end
  initial begin
    #1 prior = runs;
    s.a[5] = 1'b1;
    #1 $display("s.a[5] %b", runs != prior);
    prior = runs;
    s.b = 8'h01;
    #1 $display("s.b %b", runs != prior);
  end
endmodule
