// 6.20.2: with signed and a range, both are kept whatever the override is.
module m;
  parameter signed [3:0] P = 0;
  task show();
    $display("%0d %0d %b", $bits(P), P, P < 0);
  endtask
endmodule
module top;
  m u0();
  m #(4'hF) u1();
  m #(8'd12) u2();
  m #(2'b11) u3();
  initial begin
    u0.show();
    u1.show();
    u2.show();
    u3.show();
  end
endmodule
