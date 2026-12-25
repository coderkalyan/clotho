// 7.12.3: the reduction methods apply to any unpacked array, associative ones included.
module top;
  int aa[string];
  int y;
  initial begin
    aa["x"] = 1;
    aa["yy"] = 2;
    aa["z"] = 4;
    y = aa.sum();
    $display("size %0d y %0d", aa.size(), y);
  end
endmodule
