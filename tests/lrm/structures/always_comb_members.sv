// 9.2.2.2, 11.5.3: always_comb can read one member and write another of the same
// structure; it is sensitive to the one it reads.
module t;
  struct {
    logic [3:0] a;
    logic [3:0] b;
  } s;

  always_comb s.b = s.a + 4'h1;

  initial begin
    s.a = 4'h1;
    #1 $display("%h", s.b);
    s.a = 4'h5;
    #1 $display("%h", s.b);
  end
endmodule
