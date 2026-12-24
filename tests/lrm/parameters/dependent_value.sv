// 23.10.3: a default follows an override of the parameter it uses; an overridden value does not.
module m;
  parameter
    word_size = 32,
    memory_size = word_size * 4096;
endmodule
module top;
  m u0();
  m #(.word_size(8)) u1();
  m u2();
  m #(.memory_size(100)) u3();
  defparam u2.word_size = 16;
  defparam u3.word_size = 2;
  initial begin
    $display("%0d %0d", u0.word_size, u0.memory_size);
    $display("%0d %0d", u1.word_size, u1.memory_size);
    $display("%0d %0d", u2.word_size, u2.memory_size);
    $display("%0d %0d", u3.word_size, u3.memory_size);
  end
endmodule
