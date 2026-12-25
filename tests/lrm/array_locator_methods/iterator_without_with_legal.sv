// The legal twin of iterator_without_with (7.12).
module top;
  int q[$] = '{3, 1};
  int r[$];
  initial begin
    r = q.min(x) with (x);
    $display("min %0d", r[0]);
  end
endmodule
