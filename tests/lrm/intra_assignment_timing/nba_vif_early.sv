// Nonblocking: the virtual interface in the target is evaluated before the delay.
interface I;
  int x = 0;
endinterface
module t;
  I a ();
  I b ();
  virtual I v;
  int src = 7;
  initial begin
    v = a;
    v.x <= #5 src;
    v = b;
    src = 9;
    #4 $display("t=4 a=%0d b=%0d", a.x, b.x);
    #2 $display("t=6 a=%0d b=%0d", a.x, b.x);
  end
endmodule
