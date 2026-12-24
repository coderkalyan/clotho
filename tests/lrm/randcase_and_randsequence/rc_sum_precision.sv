// 18.16: the sum has the maximum precision of the weights. In 8 bits,
// 200 + 100 is 44, and every number up to 44 falls to the first weight. The
// same happens in 64 bits, where the sum wraps to 2**62.
module top;
  int first, second;

  initial begin
    repeat (200)
      randcase
        8'd200 : first++;
        8'd100 : second++;
      endcase
    $display("8 bits: first %0d, second %0d", first, second);

    first = 0;
    second = 0;
    repeat (200)
      randcase
        64'hc000_0000_0000_0000 : first++;
        64'h8000_0000_0000_0000 : second++;
      endcase
    $display("64 bits: first %0d, second %0d", first, second);
  end
endmodule
