// 10.10, 10.8: an unpacked array concatenation, {} included, may appear only in an
// assignment-like context, and a comparison is not one.
module top;
  int q[$];

  initial begin
    if (q == {}) $display("empty");
    $display("done");
  end
endmodule
