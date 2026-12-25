// 6.8: var declarations are also data declarations inside a block.
module top;
  initial begin
    var int                x;
    var [3:0]              y;
    var automatic int      z = 9;
    $display("%0d %b %0d", x, y, z);
  end
endmodule
