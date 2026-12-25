// 20.7: the first argument may be a data type.
module top;
  typedef logic [16:1] Word;
  typedef int mem_t [5:2];
  initial begin
    $display("typedef: size %0d", $size(Word));
    $display("unpacked typedef: %0d %0d, left %0d", $dimensions(mem_t),
             $unpacked_dimensions(mem_t), $left(mem_t));
    $display("unpacked typedef, 2: size %0d", $size(mem_t, 2));
    $display("keyword: high %0d", $high(int));
    $display("vector: left %0d right %0d", $left(logic [2:7]), $right(logic [2:7]));
    $display("packed array: %0d", $dimensions(logic [3:0][2:1]));
  end
endmodule
