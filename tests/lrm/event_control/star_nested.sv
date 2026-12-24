// 9.4.2.2, example 4: an inner @* waits only for what its own statement reads.
// The outer one waits for that as well.
module top;
  logic a = 0, b = 0, c = 0, d = 0, x = 0;

  always @* begin
    x = a ^ b;
    $display("started at %0d", $time);
    @* x = c ^ d;
    $display("finished at %0d", $time);
  end

  initial begin
    #1 a = 1;
    #1 b = 1;  // the inner @* does not wait for b
    #1 c = 1;
    #1 d = 1;  // the outer @* waits for d
  end
endmodule
