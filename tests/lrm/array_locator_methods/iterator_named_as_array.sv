// The array operand is outside the iterator's scope, so both may have one name (7.12).
module top;
  int x[$] = '{4, 9};
  int r[$];
  initial begin
    r = x.find(x) with (x == 9);
    $display("size %0d value %0d", r.size(), r[0]);
  end
endmodule
