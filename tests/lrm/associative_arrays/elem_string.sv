// 7.8, 7.8.7: string elements are overwritten, copied and deleted like others, and
// writing one character or calling a method that stores allocates from the default.
module top;
  string w[int] = '{default: "hello"};
  string s[int], c[int];
  initial begin
    w[2][0] = "b";
    $display("character %s", w[2]);
    w[1].putc(0, "j");
    $display("putc %s", w[1]);
    s[1].itoa(42);
    $display("itoa %s", s[1]);
    s[1] = "abc";
    s[1] = "de";
    $display("overwritten %s", s[1]);
    c = s;
    c[1] = "x";
    $display("copied %s %s", s[1], c[1]);
    s.delete(1);
    $display("deleted num %0d %0d", s.num(), c.num());
  end
endmodule
