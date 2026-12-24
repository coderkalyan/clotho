// 6.20.2: with no type and no range, size and sign are those of the final value.
module m;
  parameter P = 3'h4;
  task show();
    $display("%0d %h %b", $bits(P), P, P < 0);
  endtask
endmodule
module top;
  m u0();
  m #(8'shFF) u1();
  m #(8'hFF) u2();
  m #(100'h8000000000000000000000001) u3();
  initial begin
    u0.show();
    u1.show();
    u2.show();
    u3.show();
  end
endmodule
