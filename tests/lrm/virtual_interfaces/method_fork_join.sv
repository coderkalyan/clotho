// The processes of a fork-join in an interface task write, and wait on, the
// members of the instance the task was called in.
interface bus;
  logic go = 0;
  int x = 0;
  int y = 0;

  task automatic both(int k);
    fork
      #1 x = k;
      begin
        @(posedge go);
        y = k;
      end
    join
  endtask
endinterface

module top;
  bus a();
  bus b();
  virtual bus w = a, v = b;

  initial #3 b.go = 1;
  initial #5 a.go = 1;

  initial begin
    fork
      begin
        w.both(1);
        $display("a done at %0d", $time);
      end
      begin
        v.both(2);
        $display("b done at %0d", $time);
      end
    join
    $display("a %0d %0d", a.x, a.y);
    $display("b %0d %0d", b.x, b.y);
  end
endmodule
