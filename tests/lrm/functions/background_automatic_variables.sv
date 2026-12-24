// 6.21, 13.4.4: the variables of an automatic function live as long as the
// processes it spawned, separately for each call.
module top;
  function automatic void f(int n);
    int l = n * 10;
    fork
      #n $display("%0d %0d", $time, l);
    join_none
  endfunction

  initial begin
    f(2);
    f(1);
  end
endmodule
