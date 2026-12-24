// 16.14.6 (c): each procedure infers its own clock, with the edge identifier that it is written with.
module t;
  bit a, b;
  bit ok = 1;
  always @(negedge a)
    assert property (ok) $display("negedge at %0d", $time); else $display("fail");
  always @(edge b)
    assert property (ok) $display("edge at %0d", $time); else $display("fail");
  initial begin
    #10 a = 1;
    #10 a = 0;
    #10 b = 1;
    #10 b = 0;
    #10 $finish;
  end
endmodule
