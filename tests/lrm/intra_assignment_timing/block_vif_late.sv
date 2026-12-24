// Blocking: the virtual interface in the target is evaluated after the delay.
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
    v.x = #5 src;
    $display("a=%0d b=%0d", a.x, b.x);
  end
  initial begin
    #2 v = b;
    src = 9;
  end
endmodule
