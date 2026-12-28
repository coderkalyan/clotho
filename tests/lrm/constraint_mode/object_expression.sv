// The object is any expression that yields a handle. The function is called once
// for each constraint_mode() call, and the argument once for each unnamed call.
class A;
  rand int x;
  constraint c { x == 3; }
  constraint d { x < 10; }
endclass

module top;
  A a;
  int calls, argcalls, mode;

  function automatic A get();
    calls++;
    return a;
  endfunction

  function automatic bit one();
    argcalls++;
    return 1;
  endfunction

  initial begin
    a = new;
    calls = 0;
    argcalls = 0;
    get().c.constraint_mode(0);
    $display("mode=%0d calls=%0d", a.c.constraint_mode(), calls);
    mode = get().c.constraint_mode();
    $display("mode=%0d calls=%0d", mode, calls);
    get().constraint_mode(1);
    $display("mode=%0d calls=%0d", a.c.constraint_mode(), calls);
    get().constraint_mode(one());
    $display("mode=%0d calls=%0d argcalls=%0d", a.c.constraint_mode(), calls, argcalls);
    $finish;
  end
endmodule
