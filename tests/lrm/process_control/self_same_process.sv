// 9.7: self() returns the process making the call, however often it is asked.
module t;
  process first, after_delay, in_task, in_function;
  process pass[2];
  int n = 0;

  task ask_in_task();
    #1 in_task = process::self();
  endtask

  function process ask_in_function();
    return process::self();
  endfunction

  initial begin
    first = process::self();
    #1 after_delay = process::self();
    ask_in_task();
    in_function = ask_in_function();
    #5;
    $display("first is null: %0d", first == null);
    $display("same after a delay: %0d", after_delay == first);
    $display("same in a task: %0d", in_task == first);
    $display("same in a function: %0d", in_function == first);
    $display("same in the next pass of always: %0d", pass[0] == pass[1]);
  end

  always begin
    pass[n] = process::self();
    n = n + 1;
    #1;
    wait (n < 2);
  end
endmodule
