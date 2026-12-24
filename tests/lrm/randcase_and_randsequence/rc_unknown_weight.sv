// 18.16: an unknown weight counts as zero, but its width still counts for the
// precision of the sum: 200 + 100 does not wrap in 12 bits.
module top;
  logic [11:0] wide;
  int n[3];

  initial begin
    wide = 'x;
    repeat (1000)
      randcase
        wide   : n[0]++;
        8'd200 : n[1]++;
        8'd100 : n[2]++;
      endcase
    $display("unknown %0d, others seen %0d %0d", n[0], n[1] > 0, n[2] > 0);
  end
endmodule
