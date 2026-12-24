// 12.7.4, 12.4, 11.4.5: a condition is true if it differs from zero. One known 1
// bit is enough for that, whatever the other bits; x and z alone are not.
module t;
  logic [3:0] cond;
  int runs;

  initial begin
    runs = 0;
    cond = 4'b0100;
    while (cond) begin
      runs++;
      cond >>= 1;
    end
    $display("known %0d", runs);
    runs = 0;
    cond = 4'b1x0z;
    while (cond) begin
      runs++;
      cond = 0;
    end
    $display("partly known %0d", runs);
    runs = 0;
    cond = 'x;
    while (cond) begin
      runs++;
      cond = 0;
    end
    $display("x %0d", runs);
    runs = 0;
    cond = 'z;
    while (cond) begin
      runs++;
      cond = 0;
    end
    $display("z %0d", runs);
  end
endmodule
