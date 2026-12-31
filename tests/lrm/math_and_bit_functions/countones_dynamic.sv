// 20.9: $countones counts in all the bits that a dynamically sized operand would stream now.
module top;
  class C;
    byte a = 8'h07;
    byte list [$];
  endclass
  byte q [$];
  C o;
  initial begin
    $display("empty queue onehot %b", $onehot(q));
    o = new;
    o.list = '{8'h01, 8'h01};
    $display("object %0d", $countones(o));
  end
endmodule
