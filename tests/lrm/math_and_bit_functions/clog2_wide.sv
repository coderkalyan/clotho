// 20.8.1: the argument can be a vector of any size, and the result is exact.
module top;
  logic [63:0] d;
  logic [99:0] w;
  initial begin
    d = 64'h0000_0100_0000_0001;
    $display("2**40+1 %0d", $clog2(d));
    d = 64'h8000_0000_0000_0001;
    $display("2**63+1 %0d", $clog2(d));
    w = 100'b1 << 99;
    $display("2**99 %0d", $clog2(w));
    w[0] = 1'b1;
    $display("2**99+1 %0d", $clog2(w));
  end
endmodule
