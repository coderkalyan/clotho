// 6.20.6: a const cannot be written through an output argument either.
module top;
  const int c = 3;
  task set(output int x);
    x = 1;
  endtask
  initial set(c);
endmodule
