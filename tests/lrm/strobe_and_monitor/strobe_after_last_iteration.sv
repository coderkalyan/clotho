// $strobe waits for every Active, Inactive and NBA iteration of the time step, not just the first.
module top;
  int a, b, c;

  always @(a) b <= a + 1;

  always @(b) begin
    #0 c = b + 1;
  end

  initial begin
    #10 a <= 1;
    $strobe("a=%0d b=%0d c=%0d", a, b, c);
    #10 $finish;
  end
endmodule
