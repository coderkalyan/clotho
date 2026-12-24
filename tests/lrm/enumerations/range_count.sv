// 6.19.2: name[N] generates name0 to nameN-1 with consecutive values, the first given or not.
module top;
  enum {add = 10, sub[5], after_sub} v;
  enum {r[2] = 1, after_r, lone[1]} w;
  initial begin
    $display("%0d %0d %0d %0d %0d %0d %0d", add, sub0, sub1, sub2, sub3, sub4, after_sub);
    $display("%0d %0d %0d %0d", r0, r1, after_r, lone0);
  end
endmodule
