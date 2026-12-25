// 20.9, 6.24.3: an associative array is a bit-stream type; the values of its
// elements are counted, not the indices.
module top;
  bit [3:0] a [int];
  initial begin
    a[5] = 4'b0111;
    a[-1] = 4'b0001;
    $display("ones %0d", $countones(a));
    $display("zeros %0d", $countbits(a, '0));
  end
endmodule
