// 15.5.3, 9.4.2: an event control on triggered detects its change to true.
module t;
   event e;
   initial @(e.triggered) $display("woke at %0d", $time);
   initial #2 -> e;
endmodule
