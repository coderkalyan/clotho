// 6.20.2: with a range and no type, the range is kept and the parameter is unsigned.
module m;
  parameter [7:0] P = 8'sh7F;
  task show();
    $display("%0d %0d %b", $bits(P), P, P < 0);
  endtask
endmodule
module top;
  m u0();
  m #(-1) u1();
  m #(2'sb10) u2();
  m #(12'hABC) u3();
  initial begin
    u0.show();
    u1.show();
    u2.show();
    u3.show();
  end
endmodule
