// 6.20.2, 5.9: a string literal gives an untyped parameter 8 bits a character; a string stays a string.
module m #(parameter U = "ab", parameter string S = "ab");
  task show();
    $display("%0d %s %h", $bits(U), U, U[7:0]);
    $display("%0d %s", S.len(), S);
  endtask
endmodule
module top;
  m u0();
  m #("wxyz", "hello") u1();
  initial begin
    u0.show();
    u1.show();
  end
endmodule
