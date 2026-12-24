// 9.4.2: a function call changes value with its argument, and is an event only
// if its result changes.
module top;
  int v = 0, w = 0;

  function automatic int tens(input int x, input int y);
    return (x + y) / 10;
  endfunction

  always @(tens(v, w)) $display("change at %0d", $time);

  initial begin
    #1 v = 5;   // 0
    #1 v = 12;  // 1
    #1 w = 3;   // 1
    #1 w = 8;   // 2
  end
endmodule
