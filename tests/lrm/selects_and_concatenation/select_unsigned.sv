// 11.8.1: a select of a signed vector is unsigned, a part-select even when it
// covers the whole vector.
module t;
  logic signed [7:0] s = -8'sd1;
  int                r;
  initial begin
    r = s[0];
    $display("bit %0d", r);
    r = s[7:0];
    $display("part %0d", r);
  end
endmodule
