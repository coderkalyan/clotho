// 25.7.4, 9.6.2: disabling an extern forkjoin task through the interface
// instance disables every call of it, in every module, but only on that instance.
interface bus;
  extern forkjoin task work();
  modport target (export work);
endinterface

module worker #(parameter int D = 1) (bus.target p);
  bit finished = 0;
  task p.work();
    #D finished = 1;
  endtask
endmodule

module top;
  bus b();
  bus other();
  worker #(10) w1(.p(b));
  worker #(20) w2(.p(b));
  worker #(10) w3(.p(other));
  time first, second, elsewhere;
  initial begin
    #1 b.work();
    first = $time;
  end
  initial begin
    #3 b.work();
    second = $time;
  end
  initial begin
    #1 other.work();
    elsewhere = $time;
  end
  initial #5 disable b.work;
  initial begin
    #30 $display("first call returned at %0d", first);
    $display("second call returned at %0d", second);
    $display("call on the other bus returned at %0d", elsewhere);
    $display("finished: %b %b, other bus %b", w1.finished, w2.finished, w3.finished);
  end
endmodule
