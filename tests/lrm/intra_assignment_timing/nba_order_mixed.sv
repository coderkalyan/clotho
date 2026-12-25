// An update released by an event follows the plain and delayed updates created before it.
// Ruling on 4.6 b), 10.4.2 and 15.5.1 for w and d: an update is created when its event
// occurs or its delay ends, not when its statement executes. The text leaves this open.
module t;
  event e1, e2, e3;
  bit clk = 0;
  int y = 0, z = 0, w = 0, d = 0;
  initial begin
    y <= 2;
    y <= @e1 1;
    -> e1;
  end
  initial begin
    z <= #1 1;
    z <= @e2 2;
    #1 -> e2;
  end
  initial begin
    w <= @e3 1;
    #1 w <= 2;
    -> e3;
  end
  initial begin
    d <= @(posedge clk) 2;
    d <= #1 1;
    #1 clk = 1;
  end
  initial begin
    #2 $display("after plain y=%0d", y);
    $display("after delayed z=%0d", z);
    $display("event statement before plain w=%0d", w);
    $display("event statement before delayed d=%0d", d);
  end
endmodule
