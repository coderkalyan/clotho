// 20.7: the dimensions of a selected subarray are those that remain.
module top;
  logic [3:0][2:1] n [1:5][2:8];
  initial begin
    $display("n[2]: %0d %0d, left %0d right %0d", $dimensions(n[2]),
             $unpacked_dimensions(n[2]), $left(n[2]), $right(n[2]));
    $display("n[2][3]: %0d %0d, left %0d right %0d", $dimensions(n[2][3]),
             $unpacked_dimensions(n[2][3]), $left(n[2][3]), $right(n[2][3]));
    $display("n[2][3][1]: %0d %0d, left %0d right %0d", $dimensions(n[2][3][1]),
             $unpacked_dimensions(n[2][3][1]), $left(n[2][3][1]), $right(n[2][3][1]));
  end
endmodule
