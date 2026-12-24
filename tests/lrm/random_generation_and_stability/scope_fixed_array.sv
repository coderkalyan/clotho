// 18.12, 18.4: an unpacked array argument has all of its elements randomized.
module top;
  bit [7:0] m [4];
  int       ok;

  initial begin
    ok = std::randomize(m) with { foreach (m[i]) m[i] == 3 * i + 1; };
    $display("ok=%0d", ok);
    $display("%0d %0d %0d %0d", m[0], m[1], m[2], m[3]);
  end
endmodule
