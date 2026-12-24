// 12.7.1 b), 12.4: any nonzero known value is true; x and z count as zero.
module t;
  logic [3:0] cond;
  int runs;

  initial begin
    runs = 0;
    for (cond = 4'b0100; cond; cond >>= 1) runs++;
    $display("known %0d", runs);
    cond = 'x;
    for (runs = 0; cond; runs++) cond = 0;
    $display("x %0d", runs);
    cond = 'z;
    for (runs = 0; cond; runs++) cond = 0;
    $display("z %0d", runs);
  end
endmodule
