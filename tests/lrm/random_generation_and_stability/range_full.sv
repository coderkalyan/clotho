// 18.13.2: the widest range has 2**32 values, a count that does not fit in 32
// bits.
module top;
  bit [31:0] v, seen_1, seen_0;

  initial begin
    repeat (200) begin
      v = $urandom_range(32'hFFFF_FFFF, 0);
      seen_1 |= v;
      seen_0 |= ~v;
    end
    $display("bits seen 1: %h", seen_1);
    $display("bits seen 0: %h", seen_0);
  end
endmodule
