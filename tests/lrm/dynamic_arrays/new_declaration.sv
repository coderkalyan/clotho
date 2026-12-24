// 7.5.1, 6.8: new[] in a declaration assignment, among other declarators; a static array
// is set before any initial procedure starts.
module test;
  int a[] = new[3], b[2], c[] = new[1];
  initial $display("%0d %0d %0d %0d", a.size(), a[2], b[1], c.size());
endmodule
