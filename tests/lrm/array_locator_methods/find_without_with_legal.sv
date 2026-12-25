// The legal twin of find_without_with (7.12.1).
module top;
  int q[$] = '{3, 0};
  int r[$];
  initial begin
    r = q.find() with (item > 0);
    $display("size %0d", r.size());
  end
endmodule
