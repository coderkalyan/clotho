// 13.2, 13.4.2: each operand is the value its own call returned, though both calls
// return it in the same static variable.
module top;
  function int add(int a, int b);
    add = a + b;
  endfunction

  initial $display("%0d", add(1, 2) * 100 + add(10, 20));
endmodule
