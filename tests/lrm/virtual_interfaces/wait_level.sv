// wait on a member through a handle is level-sensitive.
interface bus;
  int x = 0;
endinterface

module top;
  bus b();
  virtual bus v = b;

  initial begin
    #5 b.x = 1;
    #5 b.x = 2;
  end

  initial begin
    wait (v.x == 2) $display("blocked until %0d", $time);
    wait (v.x == 2) $display("already true at %0d", $time);
  end
endmodule
