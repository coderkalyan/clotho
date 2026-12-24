// 18.16: when the sum wraps to zero although not all weights are zero, the
// number drawn is 0 and falls to the first branch with a nonzero weight.
module top;
  int n[3];

  initial begin
    repeat (20)
      randcase
        8'd0   : n[0]++;
        8'd128 : n[1]++;
        8'd128 : n[2]++;
      endcase
    $display("8 bits: %0d %0d %0d", n[0], n[1], n[2]);

    n[0] = 0;
    n[1] = 0;
    n[2] = 0;
    repeat (20)
      randcase
        64'd0                   : n[0]++;
        64'h8000_0000_0000_0000 : n[1]++;
        64'h8000_0000_0000_0000 : n[2]++;
      endcase
    $display("64 bits: %0d %0d %0d", n[0], n[1], n[2]);
  end
endmodule
