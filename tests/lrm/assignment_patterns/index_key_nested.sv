// 10.9.1: an index key of a multidimensional array takes a pattern with its own keys and default.
module top;
  int m [2][2];
  initial begin
    m = '{1:'{0:7, default:8}, default:9};
    $display("%0d %0d", m[0][0], m[0][1]);
    $display("%0d %0d", m[1][0], m[1][1]);
  end
endmodule
