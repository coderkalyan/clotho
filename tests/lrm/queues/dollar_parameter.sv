// 6.20.7: a parameter whose value is $ is not permitted in a queue context.
module top;
  parameter int LAST = $;
  int q[$] = {1, 2, 3};
  int x;

  initial begin
    x = q[LAST];
    $display("%0d", x);
  end
endmodule
