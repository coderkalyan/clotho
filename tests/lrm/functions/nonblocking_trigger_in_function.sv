// 13.4.4, 15.5.1: a function may make a nonblocking trigger, which happens after
// it has returned: the caller is waiting by then.
module top;
  event ev;

  function void f();
    ->> ev;
  endfunction

  initial begin
    f();
    @ev $display("%0d triggered", $time);
  end
endmodule
