// 29.8, 28.16: a UDP instance takes a rise and a fall delay; to x, the lesser.
primitive copy(output o, input i);
  table
    0 : 0;
    1 : 1;
  endtable
endprimitive

module top;
  logic a = 0;
  wire y;
  copy #(7, 3) g(y, a);
  always @(y) if ($time >= 100) $display("%0d y=%b", $time, y);
  initial begin
    #100 a = 1;
    #20 a = 0;
    #20 a = 1'bx;
    #20 $finish;
  end
endmodule
