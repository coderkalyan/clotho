// A process blocked on a named event stays with the event it found when the wait
// began, also when the handle is reassigned.
interface bus;
  event e;
endinterface

module top;
  bus a();
  bus b();
  virtual bus v;

  initial begin
    v = a;
    fork
      @(v.e) $display("%0d", $time);
      #1 v = b;
      #2 -> b.e;
      #3 -> a.e;
    join
  end
endmodule
