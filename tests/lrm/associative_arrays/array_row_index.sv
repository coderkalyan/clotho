// 7.8.5, 7.4.5: a row of a two-dimensional array is an index expression for an array
// indexed by the type of the row.
module top;
  typedef logic [7:0] bytes_t[4];
  int a[bytes_t];
  bytes_t k;
  logic [7:0] grid[2][4];
  initial begin
    k = '{8'd1, 8'd2, 8'd3, 8'd4};
    a[k] = 7;
    grid[1] = k;
    k = '{8'd1, 8'd2, 8'd3, 8'd5};
    a[k] = 8;
    grid[0] = k;
    $display("row 0 %0d", a[grid[0]]);
    $display("row 1 %0d", a[grid[1]]);
    $display("num %0d", a.num());
  end
endmodule
