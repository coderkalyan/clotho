// 12.7.5, 12.4: any nonzero known value is true, a real fraction included; x
// and z are not.
module t;
  logic [3:0] cond;
  real r;
  int runs;

  initial begin
    runs = 0;
    cond = 4'b0100;
    do begin
      runs++;
      cond >>= 1;
    end while (cond);
    $display("known %0d", runs);
    runs = 0;
    cond = 'x;
    do begin
      runs++;
      if (runs == 2) cond = 0;
    end while (cond);
    $display("x %0d", runs);
    runs = 0;
    cond = 'z;
    do begin
      runs++;
      if (runs == 2) cond = 0;
    end while (cond);
    $display("z %0d", runs);
    runs = 0;
    r = 0.5;
    do begin
      runs++;
      r -= 0.25;
    end while (r);
    $display("real %0d", runs);
  end
endmodule
