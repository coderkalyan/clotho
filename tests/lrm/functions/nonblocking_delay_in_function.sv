// 13.4.4: the delay of a nonblocking assignment does not block, so a function may
// contain one, and returns without waiting for it.
module top;
  int q;

  function void f();
    q <= #5 1;
  endfunction

  initial begin
    f();
    $display("%0d returned", $time);
    #4 $display("%0d %0d", $time, q);
    #2 $display("%0d %0d", $time, q);
  end
endmodule
