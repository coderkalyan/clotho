// 7.8.7, 6.24.2, 21.3.4.3: a $cast that fails or a conversion that does not match
// makes no assignment, so nothing is allocated.
module top;
  typedef enum {LO = 5, HI = 6} level_t;
  level_t c[int];
  level_t cc[int][int];
  int n[int];
  int nn[int][int];
  int status;
  initial begin
    status = $cast(c[1], 9);
    $display("$cast %0d num %0d", status, c.num());
    status = $cast(cc[1][2], 9);
    $display("nested $cast %0d num %0d", status, cc.num());
    status = $sscanf("hello", "%d", n[1]);
    $display("$sscanf %0d num %0d", status, n.num());
    status = $sscanf("hello", "%d", nn[1][2]);
    $display("nested $sscanf %0d num %0d", status, nn.num());
  end
endmodule
