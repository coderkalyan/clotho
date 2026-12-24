// 12.7.2, 6.12.1: a real count is rounded to the nearest integer, and a half is
// rounded away from zero. A negative result is treated as zero.
module t;
  real count;
  int runs;

  initial begin
    runs = 0;
    count = 2.4;
    repeat (count) runs++;
    $display("2.4 ran %0d", runs);
    runs = 0;
    count = 2.5;
    repeat (count) runs++;
    $display("2.5 ran %0d", runs);
    runs = 0;
    count = 0.4;
    repeat (count) runs++;
    $display("0.4 ran %0d", runs);
    runs = 0;
    count = -2.7;
    repeat (count) begin
      runs++;
      if (runs == 5) break;
    end
    $display("-2.7 ran %0d", runs);
  end
endmodule
