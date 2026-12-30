// 18.12.1: the block of std::randomize() takes the constraints of a class over its
// arguments: unique (18.5.4), tolerance ranges (11.4.13) and ** (11.4.3).
module top;
  bit [3:0] x[4];
  int a, b, ok, s[2] = '{1, 2};

  initial begin
    ok = std::randomize(x) with { unique {x[0], x[1], x[2], x[3]}; foreach (x[i]) x[i] < 4; };
    $display("unique elements: ok=%0d sum=%0d xor=%0d", ok, x[0] + x[1] + x[2] + x[3], x[0] ^ x[1] ^ x[2] ^ x[3]);
    ok = std::randomize(a) with { unique {a, s[0], s[1]}; a inside {[1:3]}; };
    $display("unique with state: ok=%0d a=%0d", ok, a);
    ok = std::randomize(a, b) with { a inside {[100 +%- 1]}; a > 100; b inside {[7 +/- 2]}; b < 6; };
    $display("tolerance: ok=%0d a=%0d b=%0d", ok, a, b);
    ok = std::randomize(a, b) with { a == 3; b == a ** 2; };
    $display("power: ok=%0d a=%0d b=%0d", ok, a, b);
  end
endmodule
