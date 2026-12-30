// 11.4.14.4: a range inside a fixed-size array with a negative bound is an ordinary one.
module top;
  int m [-2:1];
  int n = -2;
  initial begin
    {>>{m with [-2:-1]}} = {32'd10, 32'd11};
    $display("%0d %0d %0d %0d", m[-2], m[-1], m[0], m[1]);
    {>>{m with [n +: 2]}} = {32'd20, 32'd21};
    $display("%0d %0d %0d %0d", m[-2], m[-1], m[0], m[1]);
  end
endmodule
