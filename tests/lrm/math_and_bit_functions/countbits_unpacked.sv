// 20.9: $countbits treats an unpacked array as one vector and keeps its x and z bits apart.
module top;
  logic [3:0] arr [2] = '{4'b01xz, 4'b1x00};
  initial begin
    $display("ones %0d", $countbits(arr, '1));
    $display("zeros %0d", $countbits(arr, '0));
    $display("x %0d", $countbits(arr, 'x));
    $display("z %0d", $countbits(arr, 'z));
    $display("x or z %0d", $countbits(arr, 'x, 'z));
  end
endmodule
