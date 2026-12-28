// The object is any expression that yields a handle. The function is called once
// for each constraint_mode() call.
class A;
  rand int x;
  constraint c { x == 3; }
endclass

module top;
  A a;
  int calls, mode;

  function automatic A get();
    calls++;
    return a;
  endfunction

  initial begin
    a = new;
    calls = 0;
    get().c.constraint_mode(0);
    $display("mode=%0d calls=%0d", a.c.constraint_mode(), calls);
    mode = get().c.constraint_mode();
    $display("mode=%0d calls=%0d", mode, calls);
    get().constraint_mode(1);
    $display("mode=%0d calls=%0d", a.c.constraint_mode(), calls);
    $finish;
  end
endmodule
