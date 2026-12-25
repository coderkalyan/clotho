// 15.5.1, 10.4.2 (ruling): ->> triggers the event its operand refers to when
// the statement executes. A later change of the index or of the event variable
// has no effect on a pending trigger.
module t;
   event ev[2];
   event v, other;
   event v0 = v;
   int i = 0;
   initial @(ev[0]) $display("index: old element at %0d", $time);
   initial @(ev[1]) $display("index: new element at %0d", $time);
   initial @v0 $display("variable: old event at %0d", $time);
   initial @other $display("variable: new event at %0d", $time);
   initial begin
      ->> #1 ev[i];
      i = 1;
      ->> #2 v;
      v = other;
   end
endmodule
