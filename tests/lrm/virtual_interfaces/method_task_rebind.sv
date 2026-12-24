// A running task stays with its instance when the handle is reassigned.
interface bus;
  int x = 0;

  task mark();
    #5 x = 1;
  endtask
endinterface

module top;
  bus a();
  bus b();
  virtual bus v;

  initial begin
    v = b;
    fork
      v.mark();
      #2 v = a;
    join
    $display("%0d %0d at %0d", a.x, b.x, $time);
  end
endmodule
