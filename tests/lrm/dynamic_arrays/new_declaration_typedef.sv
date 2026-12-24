// 7.5.1, 7.4.4: new[] in a declaration whose dynamic dimension comes from a typedef.
// A.2.4 shows only a literal [ ] after the name; that this form is legal is ruling D4.
module test;
  typedef int da_t[];
  da_t d = new[3];
  initial $display("%0d %0d", d.size(), d[2]);
endmodule
