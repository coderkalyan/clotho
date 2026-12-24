// 7.8.7, 6.16.11 to 6.16.15: each conversion method that stores into its string allocates
// the nonexistent element it is called on (ruling A4). The digits of realtoa() are the
// tool's choice, so its result is read back.
module top;
  string s[int], m[int][int];
  initial begin
    s[2].hextoa(32'h25);
    $display("hextoa %s", s[2]);
    s[3].octtoa(8);
    $display("octtoa %s", s[3]);
    s[4].bintoa(5);
    $display("bintoa %s", s[4]);
    s[5].realtoa(1.5);
    $display("realtoa %0d", s[5].atoreal() == 1.5);
    $display("num %0d", s.num());
    m[1][2].itoa(7);
    $display("nested itoa %s num %0d %0d", m[1][2], m.num(), m[1].num());
  end
endmodule
