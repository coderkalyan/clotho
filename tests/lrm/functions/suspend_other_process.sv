// 13.4 c), 9.7: a function may suspend and resume another process.
module top;
  process p;

  function void pause();
    p.suspend();
  endfunction

  function void go_on();
    p.resume();
  endfunction

  initial begin
    p = process::self();
    #2 $display("%0d resumed", $time);
  end

  initial begin
    #1 pause();
    #4 go_on();
  end
endmodule
