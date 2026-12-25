module top;
  struct {
    int pre;
    int m [5:2];
    int post;
  } s;
  struct {
    logic pre;
    logic m [2:1];
    logic post;
  } b;
  int at [5] = '{1, 6, 255, 1000000, -1000000};
  int i, k;
  initial begin
    s.pre = 7;
    s.m = '{15, 14, 13, 12};
    s.post = 8;
    for (k = 0; k < 5; k++) begin
      i = at[k];
      s.m[i] = 99;
      $display("int %0d: %0d, %0d, %0d %0d %0d %0d, %0d", i, s.m[i],
               s.pre, s.m[5], s.m[4], s.m[3], s.m[2], s.post);
    end
    b.pre = 1'b0;
    b.m = '{1'b0, 1'b0};
    b.post = 1'b0;
    for (i = 0; i <= 3; i += 3) begin
      b.m[i] = 1'b1;
      $display("bit %0d: %b, %b, %b %b, %b", i, b.m[i],
               b.pre, b.m[2], b.m[1], b.post);
    end
  end
endmodule
