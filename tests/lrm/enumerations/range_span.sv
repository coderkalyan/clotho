// 6.19.2: name[N:M] generates nameN to nameM with consecutive values, the first given or
// not. One name may head several ranges as long as the generated names differ.
module top;
  enum {add = 15, jmp[9:11], after_jmp} v;
  enum {r[2] = 1, r[2:4] = 10, one[3:3]} w;
  initial begin
    $display("span %0d %0d %0d %0d", jmp9, jmp10, jmp11, after_jmp);
    $display("same name %0d %0d %0d %0d %0d", r0, r1, r2, r3, r4);
    $display("one %0d", one3);
  end
endmodule
