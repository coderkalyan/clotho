// 7.12.2: the ordering methods do not apply to associative arrays.
module top;
  int aa[string];
  int y;
  initial begin
    aa["x"] = 1;
    aa["yy"] = 2;
    aa["z"] = 4;
    aa.sort();
    $display("size %0d y %0d", aa.size(), y);
  end
endmodule
