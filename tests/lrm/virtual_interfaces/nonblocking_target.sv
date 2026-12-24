// A nonblocking assignment evaluates the handle when it is executed. Updates
// pending from one statement keep their own instances.
interface bus;
  int x = 0;
  int y = 0;
  int hits = 0;
  always @(y) hits++;
endinterface

class driver;
  virtual bus v;
  task put(int k);
    v.x <= k;
    v.y <= #5 k;
  endtask
endclass

module top;
  bus a();
  bus b();
  bus c();
  driver d;

  initial begin
    d = new;
    d.v = b;
    d.put(1);
    d.v = a;
    d.put(2);
    d.v = c;
    #1;
    $display("x at 1: %0d %0d %0d", a.x, b.x, c.x);
    $display("y at 1: %0d %0d %0d", a.y, b.y, c.y);
    #5;
    $display("y at 6: %0d %0d %0d", a.y, b.y, c.y);
    $display("hits at 6: %0d %0d %0d", a.hits, b.hits, c.hits);
  end
endmodule
