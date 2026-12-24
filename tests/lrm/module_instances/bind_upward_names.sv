// 23.11, 23.8: a bound instance stands below its target, so an upward name in it reaches
// the target instance that holds it, to read and to write.
module tgt #(parameter int ID = 0);
  int id = ID;
  int seen = 0;
endmodule

module mon;
  initial begin
    #1;
    #(tgt.id) $display("read: %0d", tgt.id);
    tgt.seen = tgt.id * 10;
  end
endmodule

module top;
  tgt #(1) a();
  tgt #(2) b();
  bind tgt mon chk();
  initial #9 $display("written: %0d %0d", a.seen, b.seen);
endmodule
