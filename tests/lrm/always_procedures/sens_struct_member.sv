// 9.2.2.2.1, 11.5.3: a field select is a static prefix, so the other members of
// the structure are not in the list.
module top;
  struct {
    int x;
    int z;
  } s;
  int y;

  always_comb begin
    y = s.x;
    if ($time > 0) $display("run at %0d", $time);
  end

  initial begin
    #1 s.z = 5;
    #1 s.x = 5;
  end
endmodule
