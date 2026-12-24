// A $monitor called in a function or task stays active after the subroutine and its caller have ended.
module top;
  int a, b;

  function void watch_a;
    $monitor("a=%0d", a);
  endfunction

  task watch_b;
    $monitor("b=%0d", b);
  endtask

  initial begin
    watch_a;
    a = 1;
  end

  initial begin
    #20 watch_b;
    b = 1;
  end

  initial begin
    #10 a = 2;
    #20 b = 2;
    #10 $finish;
  end
endmodule
