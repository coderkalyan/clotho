// 11.5.1: a bit-select of a 2-state vector with an invalid address reads 0.
module t;
  bit [3:0] v = 4'hF;
  integer   i;
  initial begin
    i = 4;
    $display("out of range %b", v[i]);
    i = 'x;
    $display("unknown %b", v[i]);
  end
endmodule
