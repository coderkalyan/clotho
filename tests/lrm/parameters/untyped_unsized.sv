// 6.20.2: an unsized final value gives a range of at least [31:0].
module m;
  parameter P = 3'h4;
  task show();
    $display("%b %0d %b", $bits(P) >= 32, P, P - 5 < 0);
  endtask
endmodule
module top;
  m #(4) u();
  initial u.show();
endmodule
