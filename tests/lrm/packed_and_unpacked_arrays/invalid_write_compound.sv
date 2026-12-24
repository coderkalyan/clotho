module top;
  struct {
    int pre;
    int m [5:2];
    int post;
  } s;
  integer at [4] = '{6, 1, 'x, 'z};
  int k;
  initial begin
    s.pre = 7;
    s.m = '{15, 14, 13, 12};
    s.post = 8;
    for (k = 0; k < 4; k++) begin
      s.m[at[k]] += 1;
      $display("+= %0d: %0d, %0d %0d %0d %0d, %0d", at[k],
               s.pre, s.m[5], s.m[4], s.m[3], s.m[2], s.post);
      s.m[at[k]]++;
      $display("++ %0d: %0d, %0d %0d %0d %0d, %0d", at[k],
               s.pre, s.m[5], s.m[4], s.m[3], s.m[2], s.post);
    end
  end
endmodule
