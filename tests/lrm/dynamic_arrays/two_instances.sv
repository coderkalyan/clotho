// 7.5.1, 6.8: each instance has an array of its own, sized by its own parameter; new[]
// can target it by its hierarchical name.
module sub #(parameter int N = 1);
  int d[] = new[N];
endmodule

module test;
  sub #(2) s1();
  sub #(3) s2();
  initial begin
    s1.d[0] = 5;
    s1.d = new[4](s1.d);
    $display("s1 %0d: %0d", s1.d.size(), s1.d[0]);
    $display("s2 %0d: %0d", s2.d.size(), s2.d[0]);
  end
endmodule
