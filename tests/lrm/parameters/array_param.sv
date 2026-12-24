// 6.20.2: an unpacked array parameter is set as a whole, leftmost index first.
module m;
  parameter logic [31:0] P [3:0] = '{1, 2, 3, 32'h1234};
  task show();
    $display("%0d %0d %0d %h", P[3], P[2], P[1], P[0][15:8]);
  endtask
endmodule
module top;
  m u0();
  m #('{5, 6, 7, 32'hABCD}) u1();
  initial begin
    u0.show();
    u1.show();
  end
endmodule
