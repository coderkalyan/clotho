// 9.2.2.2.1, 11.5.3: m[i] is not a static prefix, so neither is m[i].x. Its
// longest static prefix is m, and all of m is in the list.
module top;
  struct {
    int x;
    int z;
  } m [2];
  int i = 1;
  int y;

  always_comb begin
    y = m[i].x;
    if ($time > 0) $display("run at %0d", $time);
  end

  initial #1 m[0].z = 5;
endmodule
