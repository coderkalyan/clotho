// 18.16: each weight has its own precision. a + b is an 8-bit sum, which is
// zero here, although the other weight has 12 bits.
module top;
  bit [7:0] a, b;
  int carry, other;

  initial begin
    a = 128;
    b = 128;
    repeat (100)
      randcase
        a + b   : carry++;
        12'h001 : other++;
      endcase
    $display("a + b %0d, other %0d", carry, other);
  end
endmodule
