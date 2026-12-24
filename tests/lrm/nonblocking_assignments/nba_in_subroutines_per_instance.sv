// 10.4.2, 13.4.4, 23.6: a nonblocking assignment in a task or a function updates the
// variable of the instance the subroutine was called in.
module driver(input var int k);
  int n = 0;

  task automatic put(input int v);
    n <= v;
    #1;
    n <= n + v;
  endtask

  function void set(input int v);
    n <= v * 2;
  endfunction

  initial begin
    #1;
    #(k);
    put(10 * k);
    #3 $display("%0d task: %0d", k, n);
    set(k);
    #1 $display("%0d function: %0d", k, n);
  end
endmodule

module top;
  driver u0(.k(1));
  driver u1(.k(5));
endmodule
