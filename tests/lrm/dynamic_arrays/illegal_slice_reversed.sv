// 7.4.5: a dynamic array runs upward from 0, and a slice follows its direction; only a
// queue gives an empty result for reversed bounds (ruling D6).
module test;
  int d[];
  int f[2];
  initial begin
    d = new[5];
    f = d[2:1];
    $display("%0d", d.size());
  end
endmodule
