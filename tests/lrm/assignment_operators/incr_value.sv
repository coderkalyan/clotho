// 11.4.2: i++ and i-- yield the old value, ++i and --i the new one.
module top;
  int i, y;
  initial begin
    i = 5;
    y = i++; $display("i++ y=%0d i=%0d", y, i);
    y = ++i; $display("++i y=%0d i=%0d", y, i);
    y = i--; $display("i-- y=%0d i=%0d", y, i);
    y = --i; $display("--i y=%0d i=%0d", y, i);
  end
endmodule
