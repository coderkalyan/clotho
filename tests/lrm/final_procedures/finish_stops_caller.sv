// $finish does not return: the function that calls it, the functions and tasks
// that called that one, and the initial procedure all stop there. Recursive calls
// that end normally return as usual.
module top;
  function automatic void stop();
    $display("stop");
    $finish;
    $display("stop went on");
  endfunction

  function automatic void f(int d);
    if (d > 0) begin
      g(d - 1);
      stop();
      $display("f went on");
    end
  endfunction

  function automatic void g(int d);
    f(d);
  endfunction

  task automatic tf(int d);
    if (d > 0) begin
      tg(d - 1);
      f(0);
      g(1);
      $display("tf went on");
    end
  endtask

  task automatic tg(int d);
    tf(d);
  endtask

  initial begin
    tf(0);
    $display("returned");
    tg(1);
    $display("initial went on");
  end

  final $display("final");
endmodule
