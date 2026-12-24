// 6.20.2: with signed and no range, the range is that of the final value and the sign is kept.
module m;
  parameter signed P = 8'hFF;
  task show();
    $display("%0d %0d %b", $bits(P), P, P < 0);
  endtask
endmodule
module top;
  m u0();
  m #(4'h8) u1();
  m #(4'h7) u2();
  initial begin
    u0.show();
    u1.show();
    u2.show();
  end
endmodule
