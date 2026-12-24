// 16.9.11: an instance must match starting from the tick at which it is reached.
module top;
  bit clk;
  bit t, a, b, e;
  int n;
  bit [1:8] tt = 8'b10001000;
  bit [1:8] ta = 8'b01000100;
  bit [1:8] tb = 8'b00100000;
  bit [1:8] te = 8'b00010001;

  sequence s;
    a ##1 b;
  endsequence

  sequence whole;
    @(posedge clk) t ##1 s ##1 e;
  endsequence

  cover property (whole) $display("match at tick %0d", n);

  initial
    for (n = 1; n <= 8; n++) begin
      t = tt[n];
      a = ta[n];
      b = tb[n];
      e = te[n];
      #5 clk = 1;
      #5 clk = 0;
    end
endmodule
