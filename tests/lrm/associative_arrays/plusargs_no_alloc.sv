// 21.6, 7.8.7: $value$plusargs that finds no match does not modify its variable, so a
// nonexistent element given there is not allocated.
module top;
  int p[int], n[int][int];
  int status;
  initial begin
    status = $value$plusargs("NOSUCH_PLUSARG=%d", p[1]);
    $display("element %0d num %0d", status, p.num());
    status = $value$plusargs("NOSUCH_PLUSARG=%d", n[1][2]);
    $display("nested %0d num %0d", status, n.num());
  end
endmodule
