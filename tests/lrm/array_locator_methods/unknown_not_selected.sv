// An expression that evaluates to x is not true, so its element is not returned (7.12.1, 12.4).
// A value with a known 1 bit differs from 0 whatever its x bits are, so it is true.
// The element comes back with its x bits.
module top;
  logic [3:0] q[$] = '{4'b0001, 4'b000x};
  logic [3:0] r[$];
  logic [1:0] v[$] = '{2'b00, 2'b1x, 2'b01, 2'bxx};
  logic [1:0] w[$];
  initial begin
    r = q.find(x) with (x == 4'b0001);
    $display("==: size %0d", r.size());
    r = q.find(x) with (x === 4'b000x);
    $display("===: size %0d value %b", r.size(), r[0]);
    w = v.find(x) with (x);
    $display("partly unknown: size %0d", w.size());
  end
endmodule
