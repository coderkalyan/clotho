// The count is evaluated once per assignment, and later changes to it have no effect.
module t;
  bit clk = 0;
  int n = 2, a = 1, q = 1, calls = 0;
  function int count();
    calls++;
    return n;
  endfunction
  initial begin
    q <= repeat (count()) @(posedge clk) 2;
    a = repeat (count()) @(posedge clk) 2;
    $display("blocking t=%0d", $time);
  end
  always @(q) $display("nonblocking t=%0d", $time);
  initial begin
    #3 n = 4;
    #18 $display("calls=%0d", calls);
  end
  // Rising edges at 2, 6, 10, 14 and 18.
  initial repeat (10) #2 clk = ~clk;
endmodule
