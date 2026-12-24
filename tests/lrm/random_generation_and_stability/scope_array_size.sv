// 18.12, 18.4: a dynamic array or queue argument is resized when its size is
// constrained, and keeps its size when it is not.
module top;
  int d[];
  int q[$];
  int ok;

  initial begin
    d = new[2];
    ok = std::randomize(d, q) with {
      d.size() == 4;
      q.size() == 3;
      foreach (d[i]) d[i] == i + 10;
      foreach (q[i]) q[i] == i + 20;
    };
    $display("ok=%0d", ok);
    $display("dynamic array:");
    foreach (d[i]) $display("  %0d", d[i]);
    $display("queue:");
    foreach (q[i]) $display("  %0d", q[i]);
    ok = std::randomize(d, q);
    $display("ok=%0d sizes=%0d %0d", ok, d.size(), q.size());
  end
endmodule
