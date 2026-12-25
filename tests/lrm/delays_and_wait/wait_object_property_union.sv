// 9.4.2, 9.4.3: a condition on a member of an unpacked union property is evaluated
// again when that property of that object changes. It is written at 1 in the first
// object, through its handle, and at 2 in the second, by a method of the class.
`timescale 1ns/1ns
module top;
  typedef union { int i; shortreal f; } word_t;

  class Holder;
    word_t word;
    task watch();
      wait (word.i == 5) $display("inside union member %0d", $time);
    endtask
    function void write();
      word.i = 5;
    endfunction
  endclass

  Holder first = new, second = new;

  initial second.watch();
  initial wait (first.word.i == 5) $display("outside union member %0d", $time);
  initial begin
    #1 first.word.i = 5;
    #1 second.write();
  end
endmodule
